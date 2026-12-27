#include "together.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "botw/clock.hpp"
#include "botw/map.hpp"
#include "botw/weather.hpp"
#include "botw/world.hpp"
#include "clock_right.hpp"
#include "players.hpp"
#include "shared_world.hpp"
#include "ui/text_util.hpp"

namespace together {
namespace {

constexpr uint64_t kSecond = base::kTicksPerSecond;

mp::Client* g_Client = nullptr;
void (*g_Show)(const char*) = nullptr;

std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;                // for all of these: the client's thread writes them, the game's reads them
struct { float hour; uint64_t at; bool known, passed; } g_Time{};
struct { uint8_t climate, weather; bool news; } g_Weather{mp::kNoClimate, mp::kNatural, true};           // news: tell the server what it is here, again
struct { mp::Place to; bool now; } g_Warp{};

bool Rule(mp::Rule rule) { return (shared_world::Rules() & rule) != 0; }

// ---- time ------------------------------------------------------------------

void SetClock() {
    if (!Rule(mp::kSharedTime) || !botw::ClockRuns()) return;              // in a talk or a cutscene it is as the game wants it
    float want;
    bool passed;
    {
        mp::Lock l(g_Busy);
        if (!g_Time.known) return;
        want = clock_right::Later(g_Time.hour, static_cast<float>(base::Ticks() - g_Time.at) / static_cast<float>(60 * kSecond));
        passed = g_Time.passed;
        g_Time.passed = false;
    }
    switch (clock_right::What(botw::Hour(), want, passed)) {
        case clock_right::kPass: botw::PassTo(want); break;
        case clock_right::kSet: botw::SetHour(want); break;
        case clock_right::kFine: break;
    }
}

void OnWait(float hour) {                                  // the server hears of it, and says whether it is so for all
    if (!Rule(mp::kSharedTime) || !(hour >= 0)) return;
    if (hour >= 24) hour -= 24;
    if (!g_Client->Waited(hour)) return;
    mp::Lock l(g_Busy);
    g_Time = {hour, base::Ticks(), true, false};
}

// ---- weather ---------------------------------------------------------------

void ShareWeather() {
    static uint8_t s_Climate = mp::kNoClimate, s_Told = mp::kNatural, s_Last = mp::kNatural;     // what the server knows; what it was a frame ago
    static uint64_t s_Since = 0;                           // it is s_Last, and nobody else's
    if (!Rule(mp::kSharedWeather)) return;
    const int found = ui::Eq(botw::MapType(), "MainField") ? botw::Climate() : -1;
    const uint8_t climate = found < 0 || found >= mp::kMostClimates ? mp::kNoClimate : static_cast<uint8_t>(found);
    uint8_t asked;
    bool news;
    {
        mp::Lock l(g_Busy);
        asked = climate == mp::kNoClimate || (g_Weather.climate != mp::kNoClimate && g_Weather.climate != climate) ? mp::kNatural : g_Weather.weather;
        news = g_Weather.news;
        g_Weather.news = false;
    }
    const uint64_t now = base::Ticks();
    if (news || climate != s_Climate) {                    // first where we are: the answer may be what the weather has to be
        s_Climate = climate;
        s_Told = mp::kNatural;
        s_Since = now;
        if (!g_Client->Weather(climate, mp::kNatural)) { mp::Lock l(g_Busy); g_Weather.news = true; }
    }
    if (asked != mp::kNatural) {
        botw::AskForWeather(static_cast<botw::Weather>(asked));
        s_Since = now;
        return;
    }
    const uint8_t weather = static_cast<uint8_t>(botw::WeatherNow());
    if (weather != s_Last || !botw::ClockRuns()) { s_Last = weather; s_Since = now; }              // a cutscene's isn't told
    if (climate == mp::kNoClimate || weather >= mp::kWeathers || weather == s_Told || now - s_Since < 2 * kSecond) return;
    if (g_Client->Weather(climate, weather)) s_Told = weather;
}

// ---- going to someone ------------------------------------------------------

void GoThere() {
    mp::Place to;
    {
        mp::Lock l(g_Busy);
        if (!g_Warp.now) return;
        g_Warp.now = false;
        to = g_Warp.to;
    }
    // A little above the ground: the other's may not be there yet.
    const bool gone = players::SameMap(to) && botw::ClockRuns() && botw::MayTravel() && botw::Warp(to.x, to.y + 0.3f, to.z);
    base::Log("to %d %d %d: %s", static_cast<int>(to.x), static_cast<int>(to.y), static_cast<int>(to.z), gone ? "on the way" : "not possible");
    if (!gone) g_Show("You can't leave here right now");
}

void OnFrame() {
    botw::Matrix link;
    if (!botw::Link(link)) return;                         // paused or loading
    SetClock();
    ShareWeather();
    GoThere();
}

}  // namespace

void Joined() {
    mp::Lock l(g_Busy);
    g_Time.known = g_Time.passed = false;
    g_Weather = {mp::kNoClimate, mp::kNatural, true};
}
void Time(float hour, bool passed) {
    mp::Lock l(g_Busy);
    g_Time = {hour, base::Ticks(), true, passed || g_Time.passed};
}
void Weather(uint8_t climate, uint8_t weather) {
    mp::Lock l(g_Busy);
    g_Weather = {climate, weather < mp::kWeathers ? weather : mp::kNatural, g_Weather.news || weather >= mp::kWeathers};
}
void Warp(const mp::Place& to) {
    mp::Lock l(g_Busy);
    g_Warp = {to, true};
}

void Start(mp::Client& client, void (*show)(const char* text)) {
    g_Client = &client;
    g_Show = show;
    botw::StartClock();
    botw::OnWait(OnWait);
    botw::StartMap();
    botw::OnFrame(OnFrame);
}

}  // namespace together
