// An example of a game: hide and seek. One player seeks, a hit with a weapon finds. No names are shown, nobody can be looked up, and nobody is hurt.
//
// It starts by itself as soon as enough players are there. Its settings are in plugins/HideAndSeek/config.cfg. It switches PvP on: without that no hit
// reaches anyone.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../plugin.h"

static const MpServer* g_Server;
static MpPlugin* g_Me;

enum { kSeeks = 1, kHides = 2 };                           // teams
static enum { kWaiting, kHiding, kSeeking } g_Step = kWaiting;
static long g_Left = 0;                                    // milliseconds of this step
static uint32_t g_LastSeeker = 0;

static std::vector<uint32_t> Here() {
    uint32_t all[64];
    return {all, all + g_Server->players(all, 64)};
}
static long Seconds(const char* key, const char* usual) { return std::max(5L, atol(g_Server->setting(g_Me->self, key, usual))); }
static std::string Name(uint32_t player) { const char* n = g_Server->player_name(player); return n ? n : "?"; }
static long Hidden() {
    const auto all = Here();
    return static_cast<long>(std::count_if(all.begin(), all.end(), [](uint32_t p) { return g_Server->team(p) == kHides; }));
}

static const char* Doing() { return g_Step == kHiding ? "Hide!" : "Seeking"; }
static void ShowBoard() {                                  // who seeks
    std::string lines;
    for (uint32_t p : Here()) if (g_Server->team(p) == kSeeks) lines += Name(p) + "\n";
    g_Server->board(0, (std::to_string(Hidden()) + " hidden, looking for them:").c_str(), lines.c_str());
}

static void End(const std::string& how) {
    g_Server->say(0, how.c_str());
    g_Server->board(0, "", "");
    g_Server->countdown(0, "", 0);
    for (uint32_t p : Here()) g_Server->set_team(p, 0);
    g_Server->show_name(0, 0, 1);
    g_Server->let_find(0, 0, 1);
    g_Step = kWaiting;
    g_Left = 1000 * Seconds("SecondsBetween", "20");
}

static void Begin(const std::vector<uint32_t>& all) {      // the next one after the last seeker, so that everyone has their turn
    const auto next = std::upper_bound(all.begin(), all.end(), g_LastSeeker);
    g_LastSeeker = next == all.end() ? all.front() : *next;
    for (uint32_t p : all) g_Server->set_team(p, p == g_LastSeeker ? kSeeks : kHides);
    g_Server->show_name(0, 0, 0);
    g_Server->let_find(0, 0, 0);
    g_Step = kHiding;
    g_Left = 1000 * Seconds("SecondsToHide", "60");
    g_Server->say(0, (Name(g_LastSeeker) + " seeks! Hide within " + std::to_string(g_Left / 1000) + " seconds").c_str());
    g_Server->countdown(0, Doing(), static_cast<int>(g_Left / 1000));
    ShowBoard();
}

static void Tick(uint32_t ms) {
    g_Left -= static_cast<long>(ms);
    if (g_Left > 0) return;
    g_Left = 0;
    if (g_Step == kWaiting) {
        const auto all = Here();                           // in the order they have come
        if (static_cast<long>(all.size()) >= std::max(2L, atol(g_Server->setting(g_Me->self, "Players", "2")))) Begin(all);
    } else if (g_Step == kHiding) {
        g_Step = kSeeking;
        g_Left = 1000 * Seconds("SecondsToSeek", "300");
        g_Server->say(0, (Name(g_LastSeeker) + " is coming!").c_str());
        g_Server->countdown(0, Doing(), static_cast<int>(g_Left / 1000));
    } else End(std::to_string(Hidden()) + " were not found. Well hidden!");
}

static int Hurting(uint32_t player, uint32_t whom, uint32_t) {
    if (g_Step == kWaiting) return 1;
    if (g_Step == kSeeking && g_Server->team(player) == kSeeks && g_Server->team(whom) == kHides) {
        g_Server->set_team(whom, kSeeks);                  // and helps from now on
        g_Server->say(0, (Name(player) + " has found " + Name(whom)).c_str());
        if (Hidden()) ShowBoard();
        else End("All were found!");
    }
    return 0;
}

static void Joined(uint32_t player) {                      // in the middle of a game: looks for the others, too
    if (g_Step == kWaiting) return;
    g_Server->set_team(player, kSeeks);
    for (int way = 0; way < 2; ++way) {
        g_Server->show_name(way ? player : 0, way ? 0 : player, 0);
        g_Server->let_find(way ? player : 0, way ? 0 : player, 0);
    }
    g_Server->countdown(player, Doing(), static_cast<int>(g_Left / 1000));
    ShowBoard();
}

static void Left(uint32_t player) {                        // is still among the players while this runs
    if (g_Step == kWaiting) return;
    const auto all = Here();
    const auto seeks = std::count_if(all.begin(), all.end(), [&](uint32_t p) { return p != player && g_Server->team(p) == kSeeks; });
    const auto hides = std::count_if(all.begin(), all.end(), [&](uint32_t p) { return p != player && g_Server->team(p) == kHides; });
    if (!seeks || !hides) End("Too few are left. The game is over");
}

MP_PLUGIN int MpPluginLoad(const MpServer* server, MpPlugin* plugin) {
    if (server->api < 4) return 0;                         // the board and the countdown are new in 4
    g_Server = server;
    g_Me = plugin;
    plugin->name = "HideAndSeek";
    plugin->version = "1.1";
    plugin->tick = Tick;
    plugin->hurting = Hurting;
    plugin->joined = Joined;
    plugin->left = Left;
    server->set_rule("PvP", 1);                            // whatever server.cfg says. Without it `hurting` is never called
    server->setting(plugin->self, "Players", "2");         // so that the file is there before anyone comes
    g_Left = 1000 * Seconds("SecondsBetween", "20");
    Seconds("SecondsToHide", "60");
    Seconds("SecondsToSeek", "300");
    return 1;
}
