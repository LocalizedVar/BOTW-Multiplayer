// An example of a game: who hunts best? Enemies give points, the better ones more, and a board shows who has how many. The best one gets a prize.
//
// It starts by itself as soon as enough players are there. Its settings are in plugins/Hunt/config.cfg. It needs SharedWorld in server.cfg: without
// that the server doesn't hear of enemies.
#include <algorithm>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include "../plugin.h"

static const MpServer* g_Server;
static MpPlugin* g_Me;
static bool g_Runs = false;
static long g_Left = 0;                                    // milliseconds until the next round begins, or this one ends
static std::map<uint32_t, int> g_Points;

static long Number(const char* key, const char* usual, long least) { return std::max(least, atol(g_Server->setting(g_Me->self, key, usual))); }
static std::string Name(uint32_t player) { const char* n = g_Server->player_name(player); return n ? n : "?"; }
static std::vector<uint32_t> Here() {
    uint32_t all[64];
    return {all, all + g_Server->players(all, 64)};
}

static int Points(const std::string& enemy) {              // "Enemy_Bokoblin_Junior", "Enemy_Lynel_Dark", ...
    const auto has = [&](const char* part) { return enemy.find(part) != std::string::npos; };
    if (has("Golem_Little")) return 2;
    if (has("Lynel") || has("Golem") || has("Giant") || has("Sandworm")) return 20;
    if (has("Guardian")) return 10;
    return has("_Junior") || has("Chuchu") || has("Keese") ? 1 : has("_Middle") ? 2 : 4;
}

static std::vector<std::pair<int, uint32_t>> Best() {      // the best one first
    std::vector<std::pair<int, uint32_t>> all;
    for (const auto& [player, points] : g_Points) if (g_Server->player_name(player)) all.emplace_back(points, player);
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    return all;
}

static void ShowBoard() {
    std::string lines;
    for (const auto& [points, player] : Best()) lines += Name(player) + "\t" + std::to_string(points) + "\n";
    g_Server->board(0, "Hunt", lines.c_str());
}

static void Begin() {
    g_Runs = true;
    g_Left = 1000 * Number("Seconds", "600", 10);
    g_Points.clear();
    for (uint32_t p : Here()) g_Points[p] = 0;
    g_Server->say(0, "The hunt begins! Every enemy counts");
    g_Server->countdown(0, "Hunt", static_cast<int>(g_Left / 1000));
    ShowBoard();
}

static void End() {
    g_Runs = false;
    g_Left = 1000 * Number("SecondsBetween", "60", 1);
    g_Server->board(0, "", "");
    const auto all = Best();
    if (all.empty() || !all.front().first) return g_Server->say(0, "The hunt is over, and nobody has any points");
    for (const auto& [points, player] : all) {             // several can be the best
        if (points != all.front().first) break;
        g_Server->say(0, (Name(player) + " wins the hunt with " + std::to_string(points) + " points").c_str());
        g_Server->give(player, g_Server->setting(g_Me->self, "Prize", "PutRupee_Gold"));
    }
}

static void Tick(uint32_t ms) {
    g_Left = std::max(0L, g_Left - static_cast<long>(ms));
    if (g_Left) return;
    if (g_Runs) End();
    else if (static_cast<long>(Here().size()) >= Number("Players", "2", 1)) Begin();
}

static void Killed(uint32_t player, const char* enemy) {
    if (!g_Runs) return;
    g_Points[player] += Points(enemy);
    ShowBoard();
}

static void Joined(uint32_t player) {                      // may still take part
    if (!g_Runs) return;
    g_Points[player] = 0;
    g_Server->countdown(player, "Hunt", static_cast<int>(g_Left / 1000));
    ShowBoard();
}

static void Left(uint32_t player) {
    if (g_Points.erase(player) && g_Runs) ShowBoard();
}

MP_PLUGIN int MpPluginLoad(const MpServer* server, MpPlugin* plugin) {
    if (server->api < 4) return 0;                         // boards and `killed` are new in 4
    g_Server = server;
    g_Me = plugin;
    plugin->name = "Hunt";
    plugin->version = "1.1";
    plugin->tick = Tick;
    plugin->killed = Killed;
    plugin->joined = Joined;
    plugin->left = Left;
    g_Left = 1000 * Number("SecondsBetween", "60", 1);     // so that the settings are in the file before anyone comes
    Number("Players", "2", 1);
    Number("Seconds", "600", 10);
    server->setting(plugin->self, "Prize", "PutRupee_Gold");
    return 1;
}
