// BOTW-Multiplayer-Server.exe. All its files are next to it: server.cfg, plugins/, players/, chests.txt.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <windows.h>
#include "config.hpp"
#include "plugins.hpp"
#include "server.hpp"

static std::atomic<bool> g_Stop{false}, g_Stopped{false};

static BOOL WINAPI OnEnd(DWORD) {                          // Ctrl+C, or the window is closed: Windows waits until this returns
    g_Stop = true;
    for (int i = 0; i < 40 && !g_Stopped; ++i) Sleep(100);
    return TRUE;
}

static void Say(const std::string& line) {
    const time_t t = time(nullptr);
    tm local{};
    localtime_s(&local, &t);
    printf("%02d:%02d:%02d  %s\n", local.tm_hour, local.tm_min, local.tm_sec, line.c_str());
    fflush(stdout);
}

int wmain(int argc, wchar_t** argv) {
    if (argc > 2) { puts("BOTW-Multiplayer-Server [folder]\n  The folder with server.cfg, plugins and players. Without it: where this program is."); return 1; }
    wchar_t self[32768];
    GetModuleFileNameW(nullptr, self, 32768);
    const std::filesystem::path home = argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path(self).parent_path();
    SetConsoleOutputCP(CP_UTF8);

    mp::Config config(home / "server.cfg");
    mp::ServerSetup setup;
    setup.say = Say;
    setup.name = config.Text("Name", "My BOTW server", "What players see when they join.");
    setup.address = config.Text("Address", "127.0.0.1", "127.0.0.1: only games on this PC can join.\n0.0.0.0: everyone who can reach this PC. From the internet that also needs the port opened in the router.");
    setup.port = static_cast<uint16_t>(config.Number("Port", mp::kDefaultPort, 1, 65535));
    setup.mostPlayers = static_cast<size_t>(config.Number("MaxPlayers", 16, 1, 64));
    setup.allowClientSaves = config.Yes("AllowClientSaves", true,
        "true:  everyone plays with the save file of their own game, and saves there. The server keeps nothing.\n"
        "false: the server keeps the saves, in players/. Players log in with a name and a password, which they choose when they first join.\n"
        "       Their own save files are not used and not changed while they play here.");
    setup.sharedProgression = config.Yes("SharedProgression", false,
        "A chest that one player opens is opened for everyone.\n"
        "true:  the others also get what was in it.\n"
        "false: only the player who opened it does. For the others the chest is empty.\n"
        "The opened ones are kept in chests.txt. Without that file the server starts with none.");
    setup.players = home / "players";
    setup.chests = home / "chests.txt";
    for (const std::string& line : config.Complaints()) Say("server.cfg: " + line);

    mp::Server server(setup);
    std::string why;
    if (!server.Start(why)) { Say("Can't start: " + why); return 1; }
    SetConsoleCtrlHandler(OnEnd, TRUE);
    {
        mp::Plugins plugins(server, home / "plugins", Say);
        plugins.Load();
        Say(setup.name + " is listening on " + setup.address + ":" + std::to_string(server.Port()) + ". Saves: " + (setup.allowClientSaves ? "the players' own" : "kept here") + ". Chests: " + (setup.sharedProgression ? "everyone gets what is in them" : "one gets what is in them") + ". Ctrl+C ends it.");
        auto last = std::chrono::steady_clock::now();
        while (!g_Stop) {
            server.Step(50);
            const auto now = std::chrono::steady_clock::now();
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count();
            if (ms < 50) continue;
            last = now;
            plugins.Tick(static_cast<uint32_t>(ms));
        }
    }
    Say("Ended");
    g_Stopped = true;
    return 0;
}
