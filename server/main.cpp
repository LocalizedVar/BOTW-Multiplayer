#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include "server.hpp"

int main(int argc, char** argv) {
    mp::ServerSetup setup;
    for (int i = 1; i < argc; ++i) {
        const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
        if (!strcmp(argv[i], "--port") && value && atoi(value) > 0 && atoi(value) < 65536) { setup.port = static_cast<uint16_t>(atoi(value)); ++i; }
        else if (!strcmp(argv[i], "--listen") && value) { setup.address = value; ++i; }
        else {
            puts("BOTW-Multiplayer-Server [--port 26190] [--listen 127.0.0.1]\n"
                 "  --listen 0.0.0.0 lets other PCs in. Without it only this one can connect.");
            return 1;
        }
    }
    setup.say = [](const std::string& line) {
        const time_t t = time(nullptr);
        tm local{};
        localtime_s(&local, &t);
        printf("%02d:%02d:%02d  %s\n", local.tm_hour, local.tm_min, local.tm_sec, line.c_str());
        fflush(stdout);
    };
    mp::Server server(setup);
    std::string why;
    if (!server.Start(why)) { setup.say(why); return 1; }
    setup.say("Listening on " + setup.address + ":" + std::to_string(server.Port()) + ", protocol " + std::to_string(mp::kProtocol) + ". Ctrl+C ends it.");
    for (;;) server.Step(1000);
}
