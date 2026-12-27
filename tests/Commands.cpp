// A plugin for the tests: does what a message on a channel says, with the functions of plugin.h that the examples don't use.
#include <cstdlib>
#include <cstring>
#include <string>
#include "../ServerSDK/plugin.h"

static const MpServer* g_Server;

static void Message(uint32_t player, const char* channel, const void* data, uint32_t size) {
    const std::string what = channel, text(static_cast<const char*>(data), size);
    const float number = static_cast<float>(atof(text.c_str()));
    MpPlace to{};
    std::string answer = "done";
    if (what == "warp" || what == "warp_elsewhere") {
        to.x = number;
        if (what == "warp_elsewhere") memcpy(to.map, "CDungeon", 9);
        answer = std::to_string(g_Server->warp(player, &to));
    } else if (what == "hour") {
        g_Server->set_hour(number, 1);
        answer = std::to_string(static_cast<int>(g_Server->hour()));
    } else if (what == "weather") g_Server->set_weather(atoi(text.c_str()));
    else if (what == "rule_off") answer = std::to_string(g_Server->set_rule(text.c_str(), 0));
    else if (what == "say") g_Server->say(player, text.c_str());
    else if (what == "kick") g_Server->kick(player, text.c_str());
    g_Server->send(player, channel, answer.data(), static_cast<uint32_t>(answer.size()));
}

MP_PLUGIN int MpPluginLoad(const MpServer* server, MpPlugin* plugin) {
    g_Server = server;
    plugin->name = "Commands";
    plugin->version = "1.0";
    plugin->message = Message;
    return server->api >= 3;
}
