// SPDX-License-Identifier: GPL-3.0-or-later
//
// The game's own warp effects where another player's puppet appears or goes
// (coop_warp_fx.h, PLAN-teleport-fx.md).

#include "coop_warp_fx.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

namespace CoopWarpFx {

namespace {

float Distance(const Vec3& a, const Vec3& b) {
    float d2 = 0.0f;
    for (std::size_t i = 0; i < 3; ++i) {
        const float d = a[i] - b[i];
        d2 += d * d;
    }
    return std::sqrt(d2);
}

bool Finite(const Vec3& v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

Look Point(std::string key, std::uint64_t life_ms) {
    return Look{"CoopWarpFx_Point", std::move(key), life_ms, false};
}

}  // namespace

const char* KindText(Kind kind) {
    switch (kind) {
    case Kind::arrive:
        return "arrive";
    case Kind::depart:
        return "depart";
    case Kind::pop:
        return "pop";
    }
    return "?";
}

std::optional<Look> ParseLook(std::string_view text) {
    const std::size_t a = text.find(':');
    if (a == std::string_view::npos || a == 0) {
        return std::nullopt;
    }
    Look look;
    look.actor = std::string(text.substr(0, a));
    std::string_view rest = text.substr(a + 1);
    const std::size_t b = rest.find(':');
    look.key = std::string(rest.substr(0, b));
    if (look.key.empty()) {
        return std::nullopt;
    }
    if (b != std::string_view::npos) {
        const std::string_view ms = rest.substr(b + 1);
        std::uint64_t v = 0;
        const auto r = std::from_chars(ms.data(), ms.data() + ms.size(), v);
        if (r.ec != std::errc() || r.ptr != ms.data() + ms.size() || v < 100 || v > 10000) {
            return std::nullopt;
        }
        look.life_ms = v;
    }
    if (look.actor == kGamePoint) {
        look.real = true;
    } else if (!IsCarrier(look.actor)) {
        return std::nullopt;  // never a create for an actor that is not ours
    }
    return look;
}

Settings SettingsFor(std::string_view mode) {
    Settings s = (mode == "pack" || mode == "1") ? DefaultSettings() : RealSettings();
    s.on = mode != "0";
    return s;
}

Settings DefaultSettings() {
    Settings s;
    s.child[std::size_t(Kind::arrive)] = Point("Farore_WarpMarker_Arrive", 2500);
    s.child[std::size_t(Kind::depart)] = Point("Farore_WarpMarker_Set", 2000);
    s.child[std::size_t(Kind::pop)] = Point("Farore_WarpMarker_Set", 1500);
    s.adult = s.child;  // the point's effects are the same size for both ages
    return s;
}

Settings RealSettings() {
    Settings s = DefaultSettings();
    for (auto* looks : {&s.child, &s.adult}) {
        for (Look& l : *looks) {
            l.actor = std::string(kGamePoint);
            l.real = true;
        }
    }
    return s;
}

bool LocalOn(const char* value) {
    return value == nullptr || *value == 0 || std::string_view(value) != "0";
}

bool GentleOn(const char* value) {
    return value == nullptr || *value == 0 || std::string_view(value) != "0";
}

bool ComOn(const char* value) {
    return value == nullptr || *value == 0 || std::string_view(value) != "0";
}

std::optional<float> ParseComAdd(std::string_view text) {
    if (text.empty() || text.size() > 16) {
        return std::nullopt;
    }
    const std::string copy(text);
    char* end = nullptr;
    const float m = std::strtof(copy.c_str(), &end);
    if (end != copy.c_str() + copy.size() || !std::isfinite(m) || m < -0.5f || m > 0.5f) {
        return std::nullopt;
    }
    return m;
}

float ComHeight(const ComHeights& heights, Body body, bool adult) {
    if (body == Body::link) {
        return adult ? heights.link_adult : heights.link_child;
    }
    return adult ? heights.saria_adult : heights.saria_child;
}

float PointLiftFor(const Settings& settings, bool local, Body body, bool adult) {
    if (local && settings.local_com) {
        return std::max(ComHeight(settings.com, body, adult) + settings.com_add, 0.05f);
    }
    return adult ? settings.point_lift_adult : settings.point_lift_child;
}

std::optional<std::uint64_t> ParseKeepMs(std::string_view text) {
    std::uint64_t v = 0;
    const auto r = std::from_chars(text.data(), text.data() + text.size(), v);
    if (text.empty() || r.ec != std::errc() || r.ptr != text.data() + text.size() || v < 300 || v > 2000) {
        return std::nullopt;
    }
    return v;
}

Seen SeenOfLocalSeat(const LocalSeat& seat, bool scene_known, const Masks& masks, bool rules) {
    Seen s;
    s.number = seat.number;
    s.adult = seat.adult;
    s.position = seat.position;
    s.held = false;
    const bool bit_ok = seat.number < 32;
    const auto bit = [&](std::uint32_t mask) { return bit_ok && (mask >> seat.number & 1u) != 0; };
    s.live = bit(masks.live);
    if (!rules) {
        s.visible = seat.shown;  // (RC1: as she is planned)
        return s;
    }
    s.local = true;
    s.body = Body::saria;  // (SeenSeats lists only the seats that play Saria)
    s.made = bit(masks.made);
    s.game_hidden = bit(masks.game_hidden);
    s.visible = seat.shown && scene_known;
    s.quiet_hide = !scene_known;
    return s;
}

Route RouteFor(bool on, std::uint64_t main_base, bool session, std::uint64_t server_now_us, bool local_on,
               bool local_seats) {
    if (!on || main_base == 0) {
        return Route::none;
    }
    if (session && server_now_us != 0) {
        return Route::online;
    }
    return local_on && local_seats ? Route::local : Route::none;
}

void Watcher::LocalArrive(Player& p, const Seen& s, std::uint64_t now_ms, const char* why) {
    p.arrive_since.reset();
    p.wait_made_ms = 0;
    if (s.live && p.live) {
        return;  // drawn all along (a read glitch, our load's first frames): she never went
    }
    if (settling_) {
        // Just after our scene changed her masks may still be the old scene's puppet: wait (below) for the settle.
        if (settings_.lead) {
            p.wait_made_ms = std::max<std::uint64_t>(now_ms, 1);
            p.wait_why = why;
        } else {
            p.arrive_since = now_ms;
        }
        return;
    }
    if (s.live) {
        // Drawn already: an effect only if she was not drawn a moment ago (no hold: parking her now would flicker).
        if (!p.live) {
            Ask(p, s.number, s.adult, Kind::arrive, s.position, now_ms, std::nullopt, why);
        }
        return;
    }
    if (!settings_.lead) {
        p.arrive_since = now_ms;  // (as before the lead: asked when she is drawn)
        return;
    }
    if (s.made) {
        // Her actor is there (parked): the effect now, and she stays parked until it has started (HoldHidden).
        if (Ask(p, s.number, s.adult, Kind::arrive, s.position, now_ms, std::nullopt, why)) {
            p.return_ms = now_ms;
            p.return_key = live_.back().key;
            p.return_started = 0;
        }
        return;
    }
    // Being made: parked until it is, then the effect (HoldHidden).
    p.wait_made_ms = std::max<std::uint64_t>(now_ms, 1);
    p.wait_why = why;
}

bool Watcher::Ask(Player& p, std::uint8_t number, bool adult, Kind kind, const Vec3& at,
                  std::uint64_t now_ms, const std::optional<Vec3>& own, const char* why) {
    const std::size_t k = std::size_t(kind);
    Look look = (adult ? settings_.adult : settings_.child)[k];
    if (look.actor.empty() || look.key.empty() || !Finite(at)) {
        return false;
    }
    // (split's gentle arrival, Settings::local_gentle: her own camera is close, so no full arrival burst and no
    // marker left glowing for the whole life)
    const bool gentle = p.local && kind == Kind::arrive && settings_.local_gentle && settings_.local_keep_ms != 0;
    if (gentle) {
        if (IsPointLook(look) && !settings_.local_key.empty() && settings_.local_key != "game") {
            look.key = settings_.local_key;
        }
        look.life_ms = std::min(look.life_ms, settings_.lead_ms + settings_.local_keep_ms);
    }
    if (settling_ && kind != Kind::arrive) {
        return false;  // went with our old scene
    }
    if (p.last_fx[k] != 0 && now_ms - p.last_fx[k] < kGapMs) {
        return false;
    }
    if (own && Finite(*own) && Distance(*own, at) > kFarM) {
        return false;  // nobody here sees it
    }
    p.last_fx[k] = now_ms;
    if (live_.size() >= kMaxLive) {
        live_.erase(live_.begin());  // the oldest
    }
    Fx fx;
    fx.key = kKeyBit | next_++;
    fx.number = number;
    fx.kind = kind;
    fx.look = look;
    fx.position = at;
    fx.place = at;
    const bool com = IsPointLook(look) && p.local && settings_.local_com;  // (split: at her center of mass)
    const float lift = IsPointLook(look) ? PointLiftFor(settings_, p.local, p.body, adult) : 0.0f;
    fx.place[1] += lift;
    fx.until_ms = now_ms + look.life_ms;
    fx.keep_ms = gentle ? settings_.local_keep_ms : 0;
    live_.push_back(fx);
    ++asked_;
    changes_.push_back("P" + std::to_string(number) + " " + KindText(kind) + " (" + why + "): " +
                       look.actor + " plays " + look.key + " at " + std::to_string(fx.place[0]) + " " +
                       std::to_string(fx.place[1]) + " " + std::to_string(fx.place[2]) + " for " +
                       std::to_string(look.life_ms) + " ms" +
                       (gentle ? " (split, gentle: gone " + std::to_string(fx.keep_ms) + " ms after it starts)" : "") +
                       (com ? " (split, center of mass: " + std::to_string(lift) + " m above the feet)" : ""));
    return true;
}

void Watcher::Step(std::uint64_t now_ms, const std::optional<std::string>& scene, bool local_hides,
                   const std::vector<Seen>& seen, const std::optional<Vec3>& own) {
    std::erase_if(live_, [now_ms](const Fx& f) { return f.until_ms <= now_ms; });
    if (!settings_.on) {
        live_.clear();
        players_.clear();
        return;
    }
    if (scene != scene_) {
        // Our scene changed: no carrier of the old one is made in the new one,
        // and no place of the old one is drawn again.
        scene_ = scene;
        scene_since_ = now_ms;
        live_.clear();
        for (auto& entry : players_) {
            Player& p = entry.second;
            p.shown.reset();
            p.hidden_by_us = false;
            p.wait_made_ms = 0;
            if (p.local && p.visible && !p.live) {
                // (local) She comes with us: shown again in the new scene, with an arrival. (Still drawn: an
                // arrival once the old scene's puppet goes, below.)
                p.visible = false;
                p.hidden_by_us = true;
            }
        }
    }
    settling_ = now_ms - scene_since_ < kSceneSettleMs;
    std::map<std::uint8_t, Player> next;
    for (const Seen& s : seen) {
        auto it = players_.find(s.number);
        if (it == players_.end()) {
            // First seen: nothing to compare with. One that may show and is
            // not drawn yet is about to be made: its arrival is shown.
            Player p;
            p.local = s.local;
            p.body = s.body;
            p.visible = s.visible;
            p.live = s.live;
            p.last = s.position;
            if (s.visible && s.live) {
                p.shown = s.position;
            }
            if (s.visible && !s.live && s.local) {
                LocalArrive(p, s, now_ms, "shown");   // (local: she joined, or was made for the first time)
            } else if (s.visible && !s.live) {
                p.arrive_since = now_ms;
                if (settings_.lead && Ask(p, s.number, s.adult, Kind::arrive, s.position, now_ms, own, "shown, lead")) {
                    p.return_ms = now_ms;   // (the lead: parked until the effect has started, HoldHidden)
                    p.return_key = live_.back().key;
                    p.arrive_since.reset();
                }
            }
            next.emplace(s.number, p);
            continue;
        }
        Player p = it->second;
        p.local = s.local;
        p.body = s.body;
        if (p.visible && !s.visible) {
            // Hidden: by our cutscene (no effect: our camera is in it), or by
            // their doing (they left our place).
            p.arrive_since.reset();
            p.wait_made_ms = 0;
            if (local_hides || s.quiet_hide) {   // (or our load, local)
                p.hidden_by_us = true;
            } else if (p.live && p.shown &&
                       Ask(p, s.number, s.adult, Kind::depart, *p.shown, now_ms, s.local ? std::nullopt : own, "left")) {
                p.depart_ms = now_ms;  // HoldShown
                p.depart_at = *p.shown;
                p.depart_key = live_.back().key;
                p.depart_started = 0;
            }
        } else if (!p.visible && s.visible && s.local) {
            // (local) Shown again: after our cutscene or load (beside player 1), a rejoin, her controller back.
            LocalArrive(p, s, now_ms, std::exchange(p.hidden_by_us, false) ? "back after a cutscene or a load" : "shown");
        } else if (!p.visible && s.visible) {
            p.arrive_since = now_ms;
            if (std::exchange(p.hidden_by_us, false)) {
                // Parked: it would show at once. Its effect is asked now, where
                // it stands, so the carrier is made while the Planner may keep
                // it parked (HoldHidden).
                if (Ask(p, s.number, s.adult, Kind::arrive, s.position, now_ms, own, "back after our cutscene")) {
                    p.return_ms = now_ms;
                    p.return_key = live_.back().key;
                    p.return_started = 0;
                }
                p.arrive_since.reset();
            } else if (settings_.lead && !s.live) {
                // The lead: asked now, where they will stand, and the Planner keeps the puppet parked
                // (HoldHidden) until the effect has started.
                if (Ask(p, s.number, s.adult, Kind::arrive, s.position, now_ms, own, "shown, lead")) {
                    p.return_ms = now_ms;
                    p.return_key = live_.back().key;
                    p.return_started = 0;
                }
                p.arrive_since.reset();
            }
        } else if (s.local && settling_ && s.visible && p.live && !s.live && !s.game_hidden) {
            // (local) Gone just after our scene changed: her old scene's puppet, made again here. An arrival.
            LocalArrive(p, s, now_ms, "made again in our new scene");
        } else if (s.visible && p.live && !s.live && p.shown && !s.game_hidden) {
            // Still meant to be shown, but no longer drawn: made again (a new
            // tunic: another actor) or lost for a moment. Its place is covered
            // until the new one is drawn.
            Ask(p, s.number, s.adult, Kind::pop, *p.shown, now_ms, s.local ? std::nullopt : own, "made again");
        } else if (s.visible && p.live && s.live) {
            const float jump = Distance(s.position, p.last);
            if (std::isfinite(jump) && (jump > kWarpM || (s.held && jump > kHeldJumpM))) {
                const std::optional<Vec3> near = s.local ? std::nullopt : own;
                Ask(p, s.number, s.adult, Kind::depart, p.last, now_ms, near, s.held ? "moved in their cutscene" : "warp");
                Ask(p, s.number, s.adult, Kind::arrive, s.position, now_ms, near, s.held ? "moved in their cutscene" : "warp");
            }
        }
        if (p.wait_made_ms != 0) {
            // (local) Her arrival waits for her puppet: asked once it is made (past our scene's settle).
            if (!s.visible) {
                p.wait_made_ms = 0;
            } else if (!settling_ && (s.live || s.made)) {
                const char* why = p.wait_why;
                LocalArrive(p, s, now_ms, why);
            } else if (now_ms - p.wait_made_ms >= kMadeWaitMs) {
                p.wait_made_ms = 0;
                p.arrive_since = now_ms;  // (not made in time: the arrival when she is drawn)
            }
        }
        if (p.arrive_since && s.visible && s.live && !p.live) {
            if (now_ms - *p.arrive_since <= kArriveWaitMs) {
                Ask(p, s.number, s.adult, Kind::arrive, s.position, now_ms, s.local ? std::nullopt : own, "shown");
            }
            p.arrive_since.reset();
        }
        if (p.arrive_since && now_ms - *p.arrive_since > kArriveWaitMs) {
            p.arrive_since.reset();
        }
        p.visible = s.visible;
        p.live = s.live;
        p.last = s.position;
        if (s.visible && s.live) {
            p.shown = s.position;
        }
        next.emplace(s.number, p);
    }
    // A player no longer listed left the session: forgotten, no effect.
    players_ = std::move(next);
}

namespace {
// A hold from `since` (0: none): until the effect started and `after` more, or `wait` if it never starts (an effect
// that starts after the wait is over does not hold again).
bool Holding(std::uint64_t since, std::uint64_t started, std::uint64_t now_ms, std::uint64_t wait, std::uint64_t after) {
    if (since == 0 || now_ms < since) {
        return false;
    }
    if (started != 0 && started <= since + wait) {
        return now_ms < std::max(started, since) + after;
    }
    return now_ms - since < wait;
}
}  // namespace

bool Watcher::HoldShown(std::uint8_t number, std::uint64_t now_ms, Vec3* at) const {
    const auto it = players_.find(number);
    if (!settings_.lead || it == players_.end() ||
        !Holding(it->second.depart_ms, it->second.depart_started, now_ms, settings_.lead_ms, settings_.vanish_ms)) {
        return false;
    }
    if (at != nullptr) {
        *at = it->second.depart_at;
    }
    return true;
}

bool Watcher::HoldHidden(std::uint8_t number, std::uint64_t now_ms) const {
    const auto it = players_.find(number);
    if (settings_.lead && it != players_.end() && it->second.wait_made_ms != 0 && now_ms >= it->second.wait_made_ms &&
        now_ms - it->second.wait_made_ms < kMadeWaitMs) {
        return true;  // (local: parked until her puppet is made and her arrival asked)
    }
    return settings_.lead && it != players_.end() &&
           Holding(it->second.return_ms, it->second.return_started, now_ms, settings_.lead_ms, settings_.reveal_ms);
}

std::string Watcher::Started(std::uint64_t key, std::uint64_t ms) {
    for (Fx& f : live_) {
        if (key != 0 && f.key == key && f.keep_ms != 0) {
            f.until_ms = std::min(f.until_ms, ms + f.keep_ms);  // (gentle: its marker goes soon after the start)
        }
    }
    for (auto& [number, p] : players_) {
        if (key != 0 && p.return_key == key && p.return_started == 0) {
            p.return_started = ms;
            return "P" + std::to_string(number) + " arrival effect started " + std::to_string(ms - std::min(ms, p.return_ms)) +
                   " ms after it was asked; the puppet shows " + std::to_string(settings_.reveal_ms) + " ms later";
        }
        if (key != 0 && p.depart_key == key && p.depart_started == 0) {
            p.depart_started = ms;
            return "P" + std::to_string(number) + " departure effect started " + std::to_string(ms - std::min(ms, p.depart_ms)) +
                   " ms after it was asked; the puppet goes " + std::to_string(settings_.vanish_ms) + " ms later";
        }
    }
    return "";
}

std::vector<std::string> Watcher::Changes() {
    return std::exchange(changes_, {});
}

bool Watcher::LinkArrive(const LinkArrival& arrival, std::uint64_t now_ms, const std::optional<Vec3>& own) {
    if (!settings_.on) {
        return false;
    }
    Player& p = links_[arrival.number];
    p.local = true;
    p.body = Body::link;
    return Ask(p, arrival.number, arrival.adult, Kind::arrive, arrival.position, now_ms, own, arrival.why);
}

bool LinkOn(const char* value) {
    return value == nullptr || *value == 0 || std::string_view(value) != "0";
}

bool LinkKeepThroughNone(bool local_frame, bool seats, bool link_on, bool local_rules) {
    return local_frame && seats && link_on && local_rules;
}

float LinkWarp::Moved(const std::vector<Mark>& marks, std::uint64_t from_ms) const {
    float most = 0.0f;
    const Mark* first = nullptr;
    for (const Mark& m : marks) {
        if (m.ms < from_ms) {
            continue;
        }
        if (first == nullptr) {
            first = &m;
        }
        most = std::max(most, Distance(first->at, m.at));
    }
    return most;
}

std::vector<LinkArrival> LinkWarp::Step(std::uint64_t now_ms, const LinkIn& in) {
    std::vector<LinkArrival> out;
    // Every extra seat's place (Saria or Link), for "another player walked into the zone".
    for (const LinkSeatIn& seat : in.seats) {
        auto& marks = seat_marks_[seat.number];
        if (seat.actor != 0 && seat.position && Finite(*seat.position)) {
            marks.push_back({now_ms, *seat.position});
        }
        std::erase_if(marks, [&](const Mark& m) { return m.ms + kHistoryMs < now_ms; });
        // A Link seat's Player made anew (a new actor): the module made it beside player 1.
        std::uint64_t& was = actors_[seat.number];
        if (seat.actor != 0 && seat.actor != was) {
            if (seat.link) {
                made_[seat.number] = seat.actor;
            }
        }
        was = seat.actor;
        if (seat.actor == 0 || !seat.link) {
            made_.erase(seat.number);
        }
        if (const auto it = made_.find(seat.number); it != made_.end() && it->second == seat.actor && seat.position &&
                                                    Finite(*seat.position) && in.first) {
            out.push_back({seat.number, in.adult, *seat.position, "split made this Link beside player 1"});
            made_.erase(it);
        }
    }
    const bool read = in.scene.has_value() && in.first.has_value() && Finite(*in.first);
    if (!read) {
        if (event_on_) {
            event_on_ = false;
            event_end_ = now_ms;
        }
        if (unread_ms_ == 0) {
            unread_ms_ = std::max<std::uint64_t>(now_ms, 1);
        }
        last_first_.reset();
        return out;
    }
    const Vec3 at = *in.first;
    if (scene_ && *in.scene != *scene_) {
        // A new scene: did another player's scene change take player 1?
        if (event_on_) {
            event_on_ = false;
            event_end_ = now_ms;
        }
        const std::uint64_t load = unread_ms_ != 0 ? unread_ms_ : now_ms;
        const char* no = nullptr;
        if (!event_seen_) {
            no = "no event before the load (a load from the menu, the title)";
        } else if (event_end_ - event_start_ > kExitEventMostMs) {
            no = "a long event before the load (his song, Farore's Wind, a story scene)";
        } else if (load > event_end_ + kBridgeMs) {
            no = "the load came long after the event";
        } else if (first_moved_ >= kStillM) {
            no = "player 1 was walked on in the event (he took the zone or the door)";
        } else if (other_moved_ < kTakerM) {
            no = "no other player walked just before the event";
        }
        char buf[160];
        std::snprintf(buf, sizeof buf, " (he moved %.2f m in the %llu ms event, another player %.2f m before it)",
                      first_moved_, static_cast<unsigned long long>(event_seen_ ? event_end_ - event_start_ : 0),
                      other_moved_);
        lines_.push_back("player 1 in " + *in.scene + ": " +
                         (no ? std::string("not brought: ") + no : std::string("brought by another player's scene change")) +
                         buf);
        pending_ = no ? 0 : std::max<std::uint64_t>(now_ms, 1);
        pending_from_ = pending_;
        event_seen_ = false;
    }
    scene_ = in.scene;
    unread_ms_ = 0;
    if (in.event) {
        if (!event_on_) {
            event_on_ = true;
            event_seen_ = true;
            event_start_ = now_ms;
            event_end_ = now_ms;
            first_moved_ = 0.0f;
            other_moved_ = 0.0f;
            const std::uint64_t from = now_ms > kBeforeMs ? now_ms - kBeforeMs : 0;
            for (const auto& [number, marks] : seat_marks_) {
                other_moved_ = std::max(other_moved_, Moved(marks, from));
            }
        } else if (last_first_) {
            first_moved_ = std::max(first_moved_, Distance(*last_first_, at));  // (from where the event began)
        }
        if (!last_first_) {
            last_first_ = at;
        }
        event_end_ = now_ms;
    } else {
        if (event_on_) {
            event_on_ = false;
            event_end_ = now_ms;
        }
        last_first_ = at;
    }
    if (pending_ != 0) {
        if (now_ms > pending_from_ + kWaitMs) {
            lines_.push_back("player 1's arrival not shown: no still moment within " + std::to_string(kWaitMs) + " ms");
            pending_ = 0;
        } else if (in.event) {
            pending_ = std::max<std::uint64_t>(now_ms, 1);   // (the entrance's event: stand kSettleMs after it)
        } else if (now_ms >= pending_ + kSettleMs) {
            out.push_back({kFirstNumber, in.adult, at, "split brought player 1 (another player's scene change)"});
            pending_ = 0;
        }
    }
    return out;
}

void Watcher::Reset() {
    links_.clear();
    players_.clear();
    live_.clear();
    changes_.clear();
    scene_.reset();
    scene_since_ = 0;
    settling_ = false;
}

}  // namespace CoopWarpFx

#ifdef LICHII_COOP

#include <chrono>
#include <cstdlib>
#include <mutex>

#include "common/logging.h"
#include "coop/host/scene.hpp"
#include "coop_character.h"
#include "coop_local_game.h"
#include "coop_local_saria.h"
#include "coop_native_player.h"
#include "coop_puppet.h"
#include "coop_spawn.h"

namespace CoopWarpFx {

namespace {

Settings FromEnv() {
    const char* mode = std::getenv("LICHII_COOP_WARP_FX");
    const std::string m = mode != nullptr ? mode : "";
    Settings s = SettingsFor(m);
    const std::pair<const char*, Kind> overrides[] = {{"LICHII_COOP_WARP_FX_ARRIVE", Kind::arrive},
                                                      {"LICHII_COOP_WARP_FX_DEPART", Kind::depart},
                                                      {"LICHII_COOP_WARP_FX_POP", Kind::pop}};
    for (const auto& [name, kind] : overrides) {
        const char* v = std::getenv(name);
        if (v == nullptr || *v == 0) {
            continue;
        }
        if (std::string_view(v) == "none") {
            s.child[std::size_t(kind)] = s.adult[std::size_t(kind)] = Look{};
            continue;
        }
        if (auto look = ParseLook(v)) {
            Look adult = *look;
            if (adult.actor == "CoopWarpFx_Link") {
                adult.actor = "CoopWarpFx_LinkAdult";  // Player_Adult's own (bigger) effects
            }
            s.child[std::size_t(kind)] = *look;
            s.adult[std::size_t(kind)] = adult;
        } else {
            LOG_WARNING(Core, "coop: warp fx: {}='{}' is not Actor:Key[:ms] with a CoopWarpFx_ actor; ignored",
                        name, v);
        }
    }
    if (const char* v = std::getenv("LICHII_COOP_WARP_FX_LEAD"); v != nullptr && *v == '0') {
        s.lead = false;
    }
    if (const char* v = std::getenv("LICHII_COOP_WARP_FX_LIFT"); v != nullptr && *v != 0) {
        char* end = nullptr;
        const float m = std::strtof(v, &end);
        if (end != v && *end == 0 && std::isfinite(m) && m >= -1.0f && m <= 5.0f) {
            s.point_lift_child = s.point_lift_adult = m;  // 0: on the ground, as before
        } else {
            LOG_WARNING(Core, "coop: warp fx: LICHII_COOP_WARP_FX_LIFT='{}' is not metres (-1 to 5); the game's lift kept",
                        v);
        }
    }
    s.local_gentle = GentleOn(std::getenv("LICHII_COOP_LOCAL_WARP_FX_GENTLE"));
    if (const char* v = std::getenv("LICHII_COOP_LOCAL_WARP_FX_KEEP_MS"); v != nullptr && *v != 0) {
        if (const auto keep = ParseKeepMs(v)) {
            s.local_keep_ms = *keep;
        } else {
            LOG_WARNING(Core, "coop: warp fx: LICHII_COOP_LOCAL_WARP_FX_KEEP_MS='{}' is not 300 to 2000 ms; {} kept", v,
                        s.local_keep_ms);
        }
    }
    s.local_com = ComOn(std::getenv("LICHII_COOP_LOCAL_WARP_FX_COM"));
    if (const char* v = std::getenv("LICHII_COOP_LOCAL_WARP_FX_COM_ADD"); v != nullptr && *v != 0) {
        if (const auto add = ParseComAdd(v)) {
            s.com_add = *add;
        } else {
            LOG_WARNING(Core, "coop: warp fx: LICHII_COOP_LOCAL_WARP_FX_COM_ADD='{}' is not metres (-0.5 to 0.5); 0 kept", v);
        }
    }
    if (const char* v = std::getenv("LICHII_COOP_LOCAL_WARP_FX_KEY"); v != nullptr && *v != 0) {
        s.local_key = v;  // ("game": the arrival look's own key; the game's search refuses a key it does not have)
    }
    if (const char* v = std::getenv("LICHII_COOP_WARP_FX_LEAD_MS"); v != nullptr && *v != 0) {
        s.lead_ms = std::min<std::uint64_t>(std::uint64_t(std::strtoull(v, nullptr, 10)), 2000);
    }
    if (const char* v = std::getenv("LICHII_COOP_WARP_FX_REVEAL_MS"); v != nullptr && *v != 0) {
        s.reveal_ms = std::min<std::uint64_t>(std::uint64_t(std::strtoull(v, nullptr, 10)), 2000);
    }
    if (const char* v = std::getenv("LICHII_COOP_WARP_FX_VANISH_MS"); v != nullptr && *v != 0) {
        s.vanish_ms = std::min<std::uint64_t>(std::uint64_t(std::strtoull(v, nullptr, 10)), 2000);
    }
    return s;
}

std::uint64_t SteadyMs() {
    return std::uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count());
}

std::mutex g_mutex;
Watcher g_watcher;  // guarded
LinkWarp g_links;   // guarded (rc2-linkwarpfx)
bool g_drawing = false;
bool g_said = false;

}  // namespace

namespace {

// Both routes' frame (Route::online: the session's remotes and the seats; Route::local: the seats only).
void Run(Route route, std::uint64_t main_base, coop::host::Session* session, const std::optional<std::string>& scene,
         bool local_event, const std::optional<Vec3>& own_position, std::uint64_t server_now_us, bool links = false,
         bool seats = false) {
    static const Settings settings = FromEnv();
    static const bool local_rules = LocalOn(std::getenv("LICHII_COOP_LOCAL_WARP_FX"));
    static const bool link_on = LinkOn(std::getenv("LICHII_COOP_LOCAL_WARP_FX_LINK"));
    if (!settings.on) {
        return;
    }
    std::lock_guard lock(g_mutex);
    if (!g_said) {
        g_said = true;
        g_watcher.Configure(settings);
        const auto& c = settings.child;
        LOG_INFO(Core, "coop: warp fx: arrive {}:{}, depart {}:{}, pop {}:{}{}; lead {} (wait at most {} ms, show {} ms "
                 "after the arrival starts, hide {} ms after the departure starts)", c[0].actor, c[0].key,
                 c[1].actor, c[1].key, c[2].actor, c[2].key,
                 c[0].real ? " (the game's own actor, no pack)" : "", settings.lead ? "on" : "off", settings.lead_ms,
                 settings.reveal_ms, settings.vanish_ms);
        LOG_INFO(Core, "coop: warp fx: a Point look's carrier is made {:.2f} m (child) / {:.2f} m (adult) above their feet",
                 settings.point_lift_child, settings.point_lift_adult);
        LOG_INFO(Core, "coop: warp fx: split screen's Saria {} (LICHII_COOP_LOCAL_WARP_FX{})",
                 local_rules ? "gets the effects with no session too" : "only online, as before",
                 local_rules ? "=0 turns that off" : "=0");
        if (settings.local_com) {
            LOG_INFO(Core, "coop: warp fx: split's center of mass: a local seat's Point look is made {:.3f} m (child) / "
                     "{:.3f} m (adult) above her feet, add {:.2f} (LICHII_COOP_LOCAL_WARP_FX_COM=0: the point lift above)",
                     PointLiftFor(settings, true, Body::saria, false), PointLiftFor(settings, true, Body::saria, true),
                     settings.com_add);
        } else {
            LOG_INFO(Core, "coop: warp fx: split's center of mass off (LICHII_COOP_LOCAL_WARP_FX_COM=0)");
        }
        if (local_rules && link_on) {
            LOG_INFO(Core, "coop: warp fx: split's Link gets the arrival too when split screen moves him (player 1 brought "
                     "by another player's scene change, a Link seat made beside player 1), at {:.3f} m (child) / {:.3f} m "
                     "(adult) (LICHII_COOP_LOCAL_WARP_FX_LINK=0: no effect for a Link, as RC2.2)",
                     PointLiftFor(settings, true, Body::link, false), PointLiftFor(settings, true, Body::link, true));
        } else {
            LOG_INFO(Core, "coop: warp fx: split's Link gets no effect ({}=0)",
                     local_rules ? "LICHII_COOP_LOCAL_WARP_FX_LINK" : "LICHII_COOP_LOCAL_WARP_FX");
        }
        if (settings.local_gentle) {
            LOG_INFO(Core, "coop: warp fx: split's gentle arrival: a Point look plays {} and its carrier goes {} ms after "
                     "it starts (LICHII_COOP_LOCAL_WARP_FX_GENTLE=0: the game's arrival burst for the whole life)",
                     settings.local_key == "game" ? std::string("its own key") : settings.local_key,
                     settings.local_keep_ms);
        } else {
            LOG_INFO(Core, "coop: warp fx: split's gentle arrival off (LICHII_COOP_LOCAL_WARP_FX_GENTLE=0)");
        }
    }
    if (route == Route::none) {
        if (g_drawing) {
            CoopSpawn::TheDirector().SetWarpFx(0, {});
            g_drawing = false;
        }
        g_watcher.Reset();
        if (LinkKeepThroughNone(links, seats, link_on, local_rules)) {
            // (rc2-linkwarpfx) Player 1 not read (a load): LinkWarp keeps the scene it left and the exit event, so the
            // new scene gets its decision and P30; no seats fed, so a Link seat's Player is not "made anew" after it.
            const std::uint64_t now_ms = SteadyMs();
            (void)g_links.Step(now_ms, LinkIn{});
            for (const auto& line : g_links.Lines()) {
                LOG_INFO(Core, "coop: warp fx: {} (t {} ms)", line, now_ms % 100000);
            }
        } else {
            g_links.Reset();
        }
        return;
    }
    const std::uint64_t now_ms = SteadyMs();
    const Masks masks{CoopPuppet::LivePuppets(), CoopPuppet::MadePuppets(), CoopPuppet::GameHiddenPuppets()};
    const std::uint32_t live = masks.live;
    // Our Link not read (a load, a reload after a void-out): as no scene, so
    // nothing is asked while the game would refuse the create (three refusals
    // in a row would turn the carriers off for the session), and the settle
    // after it holds departures and pops back.
    const std::optional<std::string> here = own_position ? scene : std::nullopt;
    const std::optional<std::string_view> ours =
        here ? std::optional<std::string_view>(*here) : std::nullopt;
    std::vector<Seen> seen;
    for (const CoopPuppet::Remote& r : CoopPuppet::Collect(route == Route::online ? session : nullptr, server_now_us)) {
        if (r.number == 0 || r.number >= 32) {
            continue;
        }
        const std::optional<std::string_view> theirs =
            r.scene ? std::optional<std::string_view>(*r.scene) : std::nullopt;
        const std::optional<std::string_view> anim =
            r.anim ? std::optional<std::string_view>(r.anim->name) : std::nullopt;
        // The Planner's own rule (coop_puppet.cpp). A stalled peer's fade is
        // left out on purpose: its puppet is kept through a hiccup, and a
        // stall must not look like a departure.
        const auto verdict = coop::host::visibility(ours, local_event, theirs, r.status, anim);
        Seen s;
        s.number = r.number;
        s.adult = r.adult;
        s.position = r.position;
        s.visible = verdict != coop::host::Visibility::hide;
        s.held = verdict == coop::host::Visibility::hold;
        s.live = (live >> r.number & 1u) != 0;
        seen.push_back(s);
    }
    if (const auto test = CoopPuppet::TestPuppetNow()) {
        // (tests only, LICHII_COOP_TEST_PUPPET_FULL=1: the test puppet, number 0, as a remote in our own scene)
        Seen s;
        s.number = 0;
        s.adult = test->adult;
        s.position = test->position;
        s.visible = test->shown;
        s.held = false;
        s.live = (live & 1u) != 0;
        seen.push_back(s);
        // (tests only, LICHII_COOP_WARP_FX_TEST_LINK=1, 2026-11-16: the same arrival effect at OUR Link, each time the
        // test puppet comes back, so the look can be compared on Link; number 31 has no puppet, so it is never drawn)
        static const bool at_link = [] { const char* e = std::getenv("LICHII_COOP_WARP_FX_TEST_LINK"); return e && *e == '1'; }();
        if (at_link && own_position) {
            Seen l;
            l.number = 31;
            l.adult = test->adult;
            l.position = *own_position;
            l.visible = test->shown;
            l.live = false;
            seen.push_back(l);
        }
    }
    for (const auto& seat : CoopLocalSaria::SeenSeats()) {
        // (local split: a Saria seat's puppet, coop_local_saria.h, as a player in our own scene; the local rules
        // unless LICHII_COOP_LOCAL_WARP_FX=0)
        seen.push_back(SeenOfLocalSeat(LocalSeat{seat.number, seat.adult, seat.position, seat.shown}, here.has_value(),
                                       masks, local_rules));
    }
    g_watcher.Step(now_ms, here, local_event, seen, own_position);
    if (route == Route::local && links && link_on && local_rules) {
        // (rc2-linkwarpfx) The local Links split screen moves: player 1 and the seats that play Link (LinkWarp).
        LinkIn li;
        li.scene = here;
        li.event = local_event;
        li.first = own_position;
        const CoopLocalGame::Game* game = CoopLocalGame::Installed();
        li.adult = game != nullptr && game->FirstAdult();
        for (const CoopLocalGame::SeatNow& seat : CoopLocalGame::Seats()) {
            LinkSeatIn s;
            s.number = CoopLocalGame::LocalNumber(seat.player);
            const auto pick = CoopCharacter::Of(seat.player);
            s.link = pick && pick->character == CoopCharacter::Character::link &&
                     !CoopLocalSaria::PlaysSaria(CoopLocalSaria::TheSwitches(), seat.player, pick);
            s.actor = seat.actor;
            Vec3 at{};
            if (seat.actor != 0 && game != nullptr &&
                game->Read(seat.actor + CoopNativePlayer::addr::kActorPosition, at.data(), sizeof at)) {
                s.position = at;
            }
            li.seats.push_back(s);
        }
        for (const LinkArrival& a : g_links.Step(now_ms, li)) {
            g_watcher.LinkArrive(a, now_ms, own_position);
        }
        for (const auto& line : g_links.Lines()) {
            LOG_INFO(Core, "coop: warp fx: {} (t {} ms)", line, now_ms % 100000);
        }
    }
    for (const auto& line : g_watcher.Changes()) {
        LOG_INFO(Core, "coop: warp fx: {} (t {} ms)", line, now_ms % 100000);
    }
    for (const Fx& f : g_watcher.Live()) {
        if (const auto played = CoopSpawn::EmittedMs(f.key)) {
            if (const std::string line = g_watcher.Started(f.key, *played); !line.empty()) {
                LOG_INFO(Core, "coop: warp fx: {} (t {} ms)", line, *played % 100000);
            }
        }
    }
    std::vector<CoopSpawn::Copy> copies;
    for (const Fx& f : g_watcher.Live()) {
        CoopSpawn::Copy c;
        c.key = f.key;
        c.actor = f.look.actor;
        c.position = f.place;  // the warp point's height for a Point look (Settings::point_lift_*)
        c.act = CoopSpawn::Act::show;
        c.place = false;  // made where it plays; never moved
        c.effect = f.look.key;
        c.real = f.look.real;
        copies.push_back(std::move(c));
    }
    if (!copies.empty() || g_drawing) {
        CoopSpawn::UseDirector();
        CoopSpawn::TheDirector().SetWarpFx(main_base, std::move(copies));
    }
    g_drawing = !g_watcher.Live().empty();
}

}  // namespace

void Frame(std::uint64_t main_base, coop::host::Session* session, const std::optional<std::string>& scene,
           bool local_event, const std::optional<Vec3>& own_position, std::uint64_t server_now_us) {
    // (with no session online, the seats of split screen keep their effects: Route::local)
    static const bool local_on = LocalOn(std::getenv("LICHII_COOP_LOCAL_WARP_FX"));
    const bool seats = local_on && session == nullptr && !CoopLocalSaria::SeenSeats().empty();
    // (`on` true here: Run itself stops at LICHII_COOP_WARP_FX=0, as before)
    Run(RouteFor(true, main_base, session != nullptr, server_now_us, local_on, seats), main_base, session, scene,
        local_event, own_position, server_now_us);
}

void LocalFrame(std::uint64_t main_base, const std::optional<std::string>& scene, bool local_event,
                const std::optional<Vec3>& own_position, bool seats) {
    static const bool local_on = LocalOn(std::getenv("LICHII_COOP_LOCAL_WARP_FX"));
    if (!local_on) {
        return;  // (RC1: nothing with no session)
    }
    Run(RouteFor(true, main_base, false, 0, local_on, seats), main_base, nullptr, scene, local_event, own_position, 0,
        true, seats);
}

bool HoldShownNow(std::uint8_t number, Vec3* at) {
    std::lock_guard lock(g_mutex);
    return g_watcher.HoldShown(number, SteadyMs(), at);
}

bool HoldHiddenNow(std::uint8_t number) {
    std::lock_guard lock(g_mutex);
    return g_watcher.HoldHidden(number, SteadyMs());
}

}  // namespace CoopWarpFx

#endif  // LICHII_COOP
