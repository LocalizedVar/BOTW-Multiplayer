// The example plugin: greets who comes, and tells the others.
#include <string>
#include "../../plugin.h"

static const MpServer* g_Server;
static MpPlugin* g_Me;

static std::string Fill(const char* key, const char* usual, const char* player) {
    std::string s = g_Server->setting(g_Me->self, key, usual);
    for (size_t at; (at = s.find("{player}")) != std::string::npos;) s.replace(at, 8, player);     // names have no braces
    return s;
}

static void Joined(uint32_t player) {
    const char* name = g_Server->player_name(player);
    if (!name) return;
    g_Server->say(player, Fill("Greeting", "Welcome, {player}!", name).c_str());
    const std::string others = Fill("ToOthers", "{player} has joined", name);
    uint32_t all[64];
    for (int i = 0, n = g_Server->players(all, 64); i < n; ++i) if (all[i] != player) g_Server->say(all[i], others.c_str());
}

static void Left(uint32_t player) {
    if (const char* name = g_Server->player_name(player)) g_Server->say(0, Fill("Goodbye", "{player} has left", name).c_str());
}

MP_PLUGIN int MpPluginLoad(const MpServer* server, MpPlugin* plugin) {
    if (server->api < 1) return 0;
    g_Server = server;
    g_Me = plugin;
    plugin->name = "Welcome";
    plugin->version = "1.0";
    plugin->joined = Joined;
    plugin->left = Left;
    Fill("Greeting", "Welcome, {player}!", "");            // so that the file is there before anyone comes
    Fill("ToOthers", "{player} has joined", "");
    Fill("Goodbye", "{player} has left", "");
    return 1;
}
