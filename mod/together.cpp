#include "together.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "botw/clock.hpp"
#include "botw/flags.hpp"
#include "botw/map.hpp"
#include "botw/weather.hpp"
#include "botw/world.hpp"
#include "climates.hpp"
#include "clock_right.hpp"
#include "moon.hpp"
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
OneMoon g_Moon;
Climates g_Climates;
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

// ---- the blood moon ----------------------------------------------------------

void ShareMoon() {
    if (!Rule(mp::kSharedMoon)) return;
    const bool here = botw::GetFlag(kMoonTonight);         // the game sets it at midnight, for the next one
    OneMoon::Do what;
    {
        mp::Lock l(g_Busy);
        what = g_Moon.Frame(here, botw::Hour(), botw::GetFlag("FirstTouchdown"), base::Ticks() / (kSecond / 1000));
    }
    if (what == OneMoon::Do::Tell) g_Client->Moon();
    if (what == OneMoon::Do::Put) base::Log("a blood moon tonight, as for the others: %d", botw::SetFlag(kMoonTonight, true));
}

// ---- weather ---------------------------------------------------------------

void ShareWeather() {
    if (!Rule(mp::kSharedWeather)) return;
    const int found = ui::Eq(botw::MapType(), "MainField") ? botw::Climate() : -1;
    const uint8_t climate = found < 0 || found >= mp::kMostClimates ? mp::kNoClimate : static_cast<uint8_t>(found);
    const uint8_t weather = static_cast<uint8_t>(botw::WeatherNow());
    uint8_t ask;
    {
        mp::Lock l(g_Busy);
        ask = g_Climates.Frame(climate, weather, botw::ClockRuns(), base::Ticks(), 2 * kSecond,
                               [](uint8_t where, uint8_t what) { return g_Client->Weather(where, what); });
    }
    if (ask != mp::kNatural) botw::AskForWeather(static_cast<botw::Weather>(ask));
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
    ShareMoon();
    ShareWeather();
    GoThere();
}

}  // namespace

void Joined() {
    mp::Lock l(g_Busy);
    g_Time.known = g_Time.passed = false;
    g_Moon.Joined();
    g_Climates.Joined();
}
void Time(float hour, bool passed) {
    mp::Lock l(g_Busy);
    g_Time = {hour, base::Ticks(), true, passed || g_Time.passed};
}
void Moon(bool tonight) {
    mp::Lock l(g_Busy);
    g_Moon.Heard(tonight);
}
void Weather(uint8_t climate, uint8_t weather) {
    mp::Lock l(g_Busy);
    g_Climates.Heard(climate, weather);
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
