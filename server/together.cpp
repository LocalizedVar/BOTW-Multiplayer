// What makes it one party: who sees whose name and place, going to each other, teams, the same time, weather and blood moon. How they fare together
// is in party.cpp, the rest of the server in server.cpp.
#include <cmath>
#include <cstdio>
#include <cstring>
#include "peer.hpp"
#include "server.hpp"

namespace mp {
namespace {

constexpr uint64_t kTimeMs = 10000;                        // how often everyone is told the time
constexpr uint64_t kWaitedMs = 5000, kWarpMs = 3000;       // between two of the same player
constexpr double kHourMs = 60000;                          // as in the game
// Between two blood moons. In the game it takes seven days, but a player who was in a shrine at midnight gets theirs the night after.
constexpr uint64_t kMoonMs = 3 * 24 * 60000;

}  // namespace

// ---- names, places, teams ----------------------------------------------------

uint8_t Server::TagOf(const Peer& of, const Peer& to) const {
    const auto hidden = [&](const Hidden& h) { return h.contains({of.number, to.number}); };
    const bool find = m_Setup.findPlayers && !hidden(m_NoPlace);
    const bool name = m_Setup.nameTags && !hidden(m_NoName);
    return static_cast<uint8_t>((name ? kTagName : 0) | (find ? kTagFind : 0) | (find && m_Setup.warpToPlayers ? kTagWarp : 0) |
                                (of.team == to.team ? kTagFriend : 0));
}

void Server::SendTag(const Peer& of, Peer& to) {
    Writer m(Kind::Tag);
    m.U32(of.number).U8(TagOf(of, to)).U8(of.team);
    Send(to, m);
    SendHealth(of, to);
    if (of.placed) SendPlace(of, to);
}

void Server::SendTags() {
    for (const auto& of : m_Peers) for (const auto& to : m_Peers) if (of != to && IsIn(of) && IsIn(to)) SendTag(*of, *to);
}

// Where someone is goes to those who are near, with how they stand, and to those who may find them. The others are told once that it isn't known any more.
void Server::SendPlace(const Peer& of, Peer& to) {
    const bool mayFind = TagOf(of, to) & kTagFind;
    const bool isNear = to.placed ? InSight(to.place, of.place) : mayFind;                         // who has just come may be anywhere
    if (of.hidden || (!isNear && !mayFind)) return NotKnown(of, to);
    to.knows.insert(of.number);
    Writer m(Kind::There);
    m.U32(of.number).Where(of.place);
    if (isNear) m.Bytes(of.pose.data(), of.pose.size());
    Send(to, m);
}

void Server::NotKnown(const Peer& of, Peer& to) {
    if (!to.knows.erase(of.number)) return;
    Writer m(Kind::There);
    m.U32(of.number).Where(Place{});
    Send(to, m);
}

void Server::Hide(Hidden& what, uint32_t of, uint32_t to, bool shown) {
    for (const auto& a : m_Peers) {
        if (!IsIn(a) || (of && a->number != of)) continue;
        for (const auto& b : m_Peers) {
            if (!IsIn(b) || a == b || (to && b->number != to)) continue;
            if (shown ? what.erase({a->number, b->number}) != 0 : what.insert({a->number, b->number}).second) SendTag(*a, *b);
        }
    }
}
void Server::ShowName(uint32_t of, uint32_t to, bool shown) { Hide(m_NoName, of, to, shown); }
void Server::LetFind(uint32_t of, uint32_t to, bool may) { Hide(m_NoPlace, of, to, may); }

void Server::SetTeam(uint32_t player, uint8_t team) {
    Peer* p = Find(player);
    if (!p || p->team == team) return;
    p->team = team;
    for (const auto& o : m_Peers) if (IsIn(o) && o.get() != p) { SendTag(*p, *o); SendTag(*o, *p); }          // also who is a friend now
}
uint8_t Server::TeamOf(uint32_t player) const { const Peer* p = Find(player); return p ? p->team : 0; }

void Server::ForgetPlayer(Peer& p) {
    const auto theirs = [&](const auto& pair) { return pair.first == p.number || pair.second == p.number; };
    std::erase_if(m_NoName, theirs);
    std::erase_if(m_NoPlace, theirs);
    for (const auto& o : m_Peers) if (o) o->knows.erase(p.number);
    LeaveClimate(p);
}

// ---- rules that may change while playing -------------------------------------

uint16_t Server::RuleBits() const {
    return static_cast<uint16_t>((m_Setup.pvp ? kPvP : 0) | (m_Setup.pvpSlowTime ? kPvPSlowTime : 0) | (m_Setup.sharedWorld ? kSharedWorld : 0) |
                                 (m_Setup.sharedTime ? kSharedTime : 0) | (m_Setup.sharedWeather ? kSharedWeather : 0) |
                                 (m_Setup.helpUp ? kHelpUp : 0) | (m_Setup.sharedMoon && m_Setup.sharedTime ? kSharedMoon : 0) |
                                 (m_Setup.sharedDiscoveries ? kSharedDiscoveries : 0));
}

bool Server::SetRule(const std::string& name, bool on) {
    const struct { const char* name; bool* value; } all[] = {
        {"PvP", &m_Setup.pvp}, {"PvPSlowTime", &m_Setup.pvpSlowTime}, {"FriendlyFire", &m_Setup.friendlyFire}, {"NameTags", &m_Setup.nameTags},
        {"FindPlayers", &m_Setup.findPlayers}, {"WarpToPlayers", &m_Setup.warpToPlayers}, {"SharedTime", &m_Setup.sharedTime},
        {"SharedWeather", &m_Setup.sharedWeather}, {"HelpUp", &m_Setup.helpUp}, {"SharedDiscoveries", &m_Setup.sharedDiscoveries},
        {"SharedBloodMoon", &m_Setup.sharedMoon}};
    for (const auto& r : all) {
        if (!SameName(name, r.name)) continue;
        if (*r.value == on) return true;
        *r.value = on;
        Writer m(Kind::RulesNow);
        m.U16(RuleBits());
        SendAll(0, m);
        if (r.value == &m_Setup.nameTags || r.value == &m_Setup.findPlayers || r.value == &m_Setup.warpToPlayers) SendTags();
        if (r.value == &m_Setup.sharedTime && on) SendTime(0, false);
        if (r.value == &m_Setup.sharedWeather) WeatherAnew();
        if (r.value == &m_Setup.sharedDiscoveries && on) SendAllFound(0);
        m_Setup.say(std::string(r.name) + " is " + (on ? "on" : "off") + " now");
        return true;
    }
    return false;
}

// ---- going to someone --------------------------------------------------------

bool Server::TakeWarp(Peer& p, Reader& fields) {
    const uint32_t whom = fields.U32();
    if (!fields.Done()) return false;
    Peer* o = Find(whom);
    if (!o || o == &p || o->leaving || Now() - p.warped < kWarpMs) return true;
    p.warped = Now();
    if (!(TagOf(*o, p) & kTagWarp)) { Say(p.number, "You can't go to " + o->player + " here"); return true; }
    if (!o->placed || o->hidden || !p.placed) { Say(p.number, "Nobody knows where " + o->player + " is"); return true; }
    if (std::string(o->place.map) != p.place.map) { Say(p.number, "You and " + o->player + " aren't in the same place: go in or out first"); return true; }
    if (o->place.motion == kInTheAir) { Say(p.number, o->player + " is in the air. Try again in a moment"); return true; }
    if (!m_Events->Warping(p.number, o->number) || p.leaving || o->leaving) return true;
    Warp(p.number, o->place);
    Say(o->number, p.player + " comes to you");
    return true;
}

bool Server::Warp(uint32_t player, Place to) {
    Peer* p = Find(player);
    if (!p || p->leaving || !p->placed || !Reader::Fine(to)) return false;
    if (!to.map[0]) Copy(to.map, p->place.map);
    if (strcmp(to.map, p->place.map) != 0) return false;
    Writer m(Kind::Warp);
    m.Where(to);
    Send(*p, m);
    return true;
}

// ---- time ----------------------------------------------------------------------
// The server's clock goes on by itself, as fast as the game's. Everyone is set right now and then; the game's own clock stands still in menus and talks.

double Server::Hour() const { return std::fmod(m_Hour + static_cast<double>(Now() - m_HourAt) / kHourMs, 24.0); }

void Server::SendTime(uint32_t to, bool passed) {
    if (!m_Setup.sharedTime) return;
    Writer m(Kind::Time);
    m.F32(static_cast<float>(Hour())).U8(passed);
    SendAll(to, m);
}

void Server::SetHour(double hour, bool passed) {
    if (!(hour >= 0 && hour < 24)) return;
    if (passed && hour < Hour()) Midnight();
    m_Hour = m_HourSeen = hour;
    m_HourAt = Now();
    SendTime(0, passed);
}

void Server::TellTime() {
    const double hour = Hour();
    if (hour < m_HourSeen) Midnight();
    m_HourSeen = hour;
    if (Now() - m_TimeTold < kTimeMs) return;
    m_TimeTold = Now();
    SendTime(0, false);
}

bool Server::TakeTime(Peer& p, Reader& fields) {
    const float hour = fields.F32();
    if (!fields.Done() || !(hour >= 0 && hour < 24)) return false;
    if (!m_Setup.sharedTime) return true;
    const bool tooSoon = Now() - p.waited < kWaitedMs;
    if (tooSoon || !m_Events->Waiting(p.number, hour)) {
        SendTime(p.number, false);                         // back to what it is for all
        return true;
    }
    p.waited = Now();
    if (hour < Hour()) Midnight();
    m_Hour = m_HourSeen = hour;
    m_HourAt = Now();
    char text[80];
    const int minutes = static_cast<int>(hour * 60 + 0.5f) % (24 * 60);
    snprintf(text, sizeof(text), "%s has waited until %d:%02d", p.player.c_str(), minutes / 60, minutes % 60);
    m_Setup.say(text);
    for (const auto& o : m_Peers) {                        // also to the one who waited: an older time may be on its way to them
        if (!IsIn(o)) continue;
        SendTime(o->number, o.get() != &p);
        if (o.get() != &p) Say(o->number, text);
    }
    return true;
}

// ---- the blood moon --------------------------------------------------------------
// Each game knows for itself when it is time for one: a day before. The first that is so far has one for all. At midnight each game brings back
// what was killed and taken, so from then on nothing of it is gone here either.

void Server::SendMoon(uint32_t to) {
    Writer m(Kind::Moon);
    m.U8(m_Moon);
    SendAll(to, m);
}

bool Server::SetMoon() {
    if (!(RuleBits() & kSharedMoon) || !Players()) return false;
    if (m_Moon) return true;
    m_Moon = true;
    m_Setup.say("There will be a blood moon tonight");
    SendMoon(0);
    return true;
}

bool Server::TakeMoon(Peer&, Reader& fields) {
    if (!fields.Done()) return false;
    if (!m_LastMoon || Now() - m_LastMoon > kMoonMs) SetMoon();
    return true;
}

void Server::Midnight() {
    if (!m_Moon) return;
    m_Moon = false;
    m_LastMoon = Now();
    m_Gone.clear();
    m_Mobs.clear();
    m_Setup.say("The blood moon has brought back what was gone");
    SendMoon(0);
}

// ---- weather -------------------------------------------------------------------
// The game rolls dice for each of its climates. Of the players in one, the first is asked: the others there get the same.

void Server::SendWeather(uint32_t to, uint8_t climate, uint8_t weather) {
    Writer m(Kind::Weather);
    m.U8(climate).U8(weather);
    SendAll(to, m);
}

void Server::LeaveClimate(Peer& p) {
    const uint8_t climate = p.climate;
    p.climate = kNoClimate;
    const auto c = m_Climates.find(climate);
    if (c == m_Climates.end() || c->second.who != p.number) return;
    m_Climates.erase(c);
    for (const auto& o : m_Peers) {                        // in the order they came to the server
        if (!IsIn(o) || o->climate != climate) continue;
        m_Climates[climate] = {o->number, kNatural};
        if (m_Weather == kNatural) SendWeather(o->number, climate, kNatural);
        return;
    }
}

bool Server::TakeWeather(Peer& p, Reader& fields) {
    const uint8_t climate = fields.U8(), weather = fields.U8();
    if (!fields.Done() || (climate >= kMostClimates && climate != kNoClimate) || (weather >= kWeathers && weather != kNatural)) return false;
    if (!m_Setup.sharedWeather) return true;
    if (p.climate != climate) {
        LeaveClimate(p);
        p.climate = climate;
        if (climate == kNoClimate) return true;
        const auto c = m_Climates.find(climate);
        if (c == m_Climates.end()) m_Climates[climate] = {p.number, kNatural};
        else if (m_Weather == kNatural && c->second.weather != kNatural) SendWeather(p.number, climate, c->second.weather);
    }
    if (climate == kNoClimate || m_Weather != kNatural) return true;
    ClimateNow& c = m_Climates[climate];
    if (c.who != p.number || c.weather == weather || weather == kNatural) return true;
    c.weather = weather;
    for (const auto& o : m_Peers) if (IsIn(o) && o.get() != &p && o->climate == climate) SendWeather(o->number, climate, weather);
    return true;
}

void Server::SetWeather(uint8_t weather) {
    if (weather >= kWeathers) weather = kNatural;
    if (m_Weather == weather) return;
    m_Weather = weather;
    WeatherAnew();
}

void Server::WeatherAnew() {                               // whoever hears that it is their own again tells what it is
    m_Climates.clear();
    for (const auto& p : m_Peers) if (p) p->climate = kNoClimate;
    SendWeather(0, kNoClimate, m_Setup.sharedWeather ? m_Weather : kNatural);
}

// ---- in and out ----------------------------------------------------------------

void Server::Introduce(Peer& p) {                          // after everyone has been told of `p`, and `p` of everyone
    for (const auto& o : m_Peers) {
        if (!IsIn(o) || o.get() == &p) continue;
        SendTag(p, *o);
        SendTag(*o, p);
        if (!o->down) continue;
        Writer m(Kind::Down);
        m.U32(o->number).U8(1);
        Send(p, m);
    }
    SendTime(p.number, false);
    if (m_Moon) SendMoon(p.number);
    if (m_Setup.sharedDiscoveries) SendAllFound(p.number);
    if (m_Setup.sharedWeather && m_Weather != kNatural) SendWeather(p.number, kNoClimate, m_Weather);
}

}  // namespace mp
