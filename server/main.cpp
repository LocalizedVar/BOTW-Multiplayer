// BOTW-Multiplayer-Server, for Windows and Linux. All its files are next to it: server.cfg, plugins/, players/, chests.txt, found.txt.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#endif
#include "config.hpp"
#include "plugins.hpp"
#include "server.hpp"

static std::atomic<bool> g_Stop{false}, g_Stopped{false};

#ifdef _WIN32
static BOOL WINAPI OnEnd(DWORD) {                          // Ctrl+C, or the window is closed: Windows waits until this returns
    g_Stop = true;
    for (int i = 0; i < 40 && !g_Stopped; ++i) Sleep(100);
    return TRUE;
}
static void EndWhenAsked() { SetConsoleCtrlHandler(OnEnd, TRUE); }
static tm Local(time_t t) { tm l{}; localtime_s(&l, &t); return l; }
#else
static void OnEnd(int) { g_Stop = true; }
static void EndWhenAsked() { for (int s : {SIGINT, SIGTERM, SIGHUP}) std::signal(s, OnEnd); }     // Ctrl+C, systemd, the terminal is closed
static tm Local(time_t t) { tm l{}; localtime_r(&t, &l); return l; }
#endif

static void Say(const std::string& line) {
    const tm local = Local(time(nullptr));
    printf("%02d:%02d:%02d  %s\n", local.tm_hour, local.tm_min, local.tm_sec, line.c_str());
    fflush(stdout);
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    if (argc > 2) { puts("BOTW-Multiplayer-Server [folder]\n  The folder with server.cfg, plugins and players. Without it: where this program is."); return 1; }
#ifdef _WIN32
    wchar_t self[32768];
    GetModuleFileNameW(nullptr, self, 32768);
    SetConsoleOutputCP(CP_UTF8);
#else
    std::error_code e;
    const std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", e);
#endif
    const std::filesystem::path home = argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path(self).parent_path();

    mp::Config config(home / "server.cfg");
    mp::ServerSetup setup;                                 // with the usual values
    setup.say = Say;
    setup.name = config.Text("Name", setup.name, "What players see when they join.");
    setup.address = config.Text("Address", setup.address,
        "127.0.0.1: only games on this PC can join.\n"
        "0.0.0.0: everyone who can reach this PC. From the internet that also needs the port opened in the router.");
    setup.port = static_cast<uint16_t>(config.Number("Port", setup.port, 1, 65535));
    const int most = static_cast<int>(setup.mostPlayers);
    setup.mostPlayers = static_cast<size_t>(config.Number("MaxPlayers", most, 1, 64, "Up to 64. Each player sees the 16 nearest others."));
    setup.allowClientSaves = config.Yes("AllowClientSaves", setup.allowClientSaves,
        "true:  everyone plays with the save file of their own game, and saves there. The server keeps nothing.\n"
        "false: the server keeps the saves, in players/. Players log in with a name and a password, which they choose when they first join.\n"
        "       Their own save files are not used and not changed while they play here.");
    setup.sharedProgression = config.Yes("SharedProgression", setup.sharedProgression,
        "A chest that one player opens is opened for everyone.\n"
        "true:  the others also get what was in it.\n"
        "false: only the player who opened it does. For the others the chest is empty.\n"
        "The opened ones are kept in chests.txt. Without that file the server starts with none.");
    setup.sharedWorld = config.Yes("SharedWorld", setup.sharedWorld,
        "true:  what one player picks up, breaks or kills is gone for everyone, enemies move and are hurt the same for all,\n"
        "       and what is dropped can be picked up by others.\n"
        "false: everyone has their own. Chests are shared either way.");
    setup.tougherEnemies = config.Number("TougherEnemies", setup.tougherEnemies, 0, 200,
        "With SharedWorld: by how many percent each further player near an enemy adds to its life. 0: it is as in the game.\n"
        "Not the bosses of the story: everyone fights their own.");
    setup.pvp = config.Yes("PvP", setup.pvp, "true: players can hurt each other.");
    setup.pvpSlowTime = config.Yes("PvPSlowTime", setup.pvpSlowTime,
        "With PvP, while another player is near:\n"
        "true:  flurry rush and slow time while aiming a bow in the air work as usual, for the one who does it.\n"
        "false: they don't.");
    setup.friendlyFire = config.Yes("FriendlyFire", setup.friendlyFire,
        "With PvP: true: players of the same team can hurt each other, too. Teams are made by plugins.");
    setup.nameTags = config.Yes("NameTags", setup.nameTags, "true: the players' names are shown above their heads.");
    setup.findPlayers = config.Yes("FindPlayers", setup.findPlayers, "true: the console shows where the others are, however far away.");
    setup.warpToPlayers = config.Yes("WarpToPlayers", setup.warpToPlayers,
        "With FindPlayers: true: players can go to each other at once, from the console.");
    setup.sharedTime = config.Yes("SharedTime", setup.sharedTime,
        "true:  it is the same time of day for everyone. Who waits at a fire or sleeps does so for all.\n"
        "false: everyone has their own.");
    setup.sharedMoon = config.Yes("SharedBloodMoon", setup.sharedMoon,
        "With SharedTime: true: when there is a blood moon for one player, all have it that night. Not who is still on the Great Plateau.");
    setup.sharedWeather = config.Yes("SharedWeather", setup.sharedWeather, "true: players in the same part of the world have the same weather.");
    setup.helpUp = config.Yes("HelpUp", setup.helpUp,
        "true:  who loses the last heart while a friend is near doesn't die at once: the friend has half a minute to come and help them up.\n"
        "       Friends are all, or with teams those of the same one. Not when another player has done it.\n"
        "false: they die as usual.");
    setup.sharedDiscoveries = config.Yes("SharedDiscoveries", setup.sharedDiscoveries,
        "true:  a shrine that one player finds is marked on everyone's map, and a tower that one activates uncovers its region for all.\n"
        "       Only from the first tower of the story on, which everyone does alone. What was found is kept in found.txt.\n"
        "false: everyone finds their own.");
    setup.players = home / "players";
    setup.chests = home / "chests.txt";
    setup.found = home / "found.txt";
    for (const std::string& line : config.Complaints()) Say("server.cfg: " + line);

    mp::Server server(setup);
    std::string why;
    if (!server.Start(why)) { Say("Can't start: " + why); return 1; }
    EndWhenAsked();
    {
        mp::Plugins plugins(server, home / "plugins", Say);
        plugins.Load();
        Say(setup.name + " is listening on " + setup.address + ":" + std::to_string(server.Port()) + ". Ctrl+C ends it.");
        Say(std::string("Saves: ") + (setup.allowClientSaves ? "the players' own" : "kept here") +
            ". Chests: " + (setup.sharedProgression ? "everyone gets what is in them" : "one gets what is in them") +
            ". World: " + (setup.sharedWorld ? "shared" : "everyone's own") + ". PvP: " + (setup.pvp ? "on" : "off") +
            ". Time: " + (setup.sharedTime ? "shared" : "everyone's own") + ". Weather: " + (setup.sharedWeather ? "shared" : "everyone's own"));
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
