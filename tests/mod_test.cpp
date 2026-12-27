// The saves of a session (mod/session_saves.cpp) without a game: the files are in memory. Needs the ModdingSDK, for its names of things.
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>
#include "base/files.hpp"
#include "client/network.hpp"

static int g_Fails = 0;
static void Check(bool ok, const char* what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++g_Fails; }

static std::map<std::string, std::string> g_Files;
static base::RedirectFunction g_Redirect = nullptr;
static base::CommitFunction g_Commit = nullptr;
static void (*g_WhileReading)() = nullptr;

namespace base {
void Sleep(unsigned ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
bool ReadWhole(const char* path, void* to, size_t most, size_t& size) {
    size = 0;
    const auto f = g_Files.find(path);
    if (f == g_Files.end()) return false;
    size = f->second.size() < most ? f->second.size() : most;
    memcpy(to, f->second.data(), size);
    if (g_WhileReading) { const auto once = g_WhileReading; g_WhileReading = nullptr; once(); }
    return true;
}
bool WriteWhole(const char* path, const void* from, size_t size) { g_Files[path] = std::string(static_cast<const char*>(from), size); return true; }
void MakeFolder(const char*) {}
void DeleteFolder(const char*) {}
void RedirectFiles(RedirectFunction redirect, CommitFunction commit) { g_Redirect = redirect; g_Commit = commit; }
}  // namespace base

#include "mod/session_saves.cpp"

static void Write(const char* name, const std::string& content) {          // as the game does
    char path[128];
    g_Redirect((std::string("save:/") + name).c_str(), base::FileUse::Write, path);
    g_Files[path] = content;
}
static std::string Send(bool kept = true) {                // one round of the client: "0/a.sav:1048576:x 1/a.sav:..."
    mp::SaveStore& store = *saves::Store();
    if (!store.Changed()) return "nothing";
    std::string out;
    char file[64];
    size_t size;
    while (store.Next(file, size)) {
        uint8_t first = 0;
        store.Get(0, &first, 1);
        out += std::string(file) + ":" + std::to_string(size) + ":" + static_cast<char>(first) + " ";
    }
    store.Done(kept);
    return out;
}

int main() {
    const auto mb = [](double n, char c) { return std::string(static_cast<size_t>(n * (1 << 20)), c); };
    saves::Start();
    saves::Store()->Clear();
    const bool before = saves::Filled();
    saves::Store()->Ready();
    const bool then = saves::Filled();
    saves::Joining();
    Check(!before && then && !saves::Filled(), "what one server has sent doesn't count for the next one");
    saves::Store()->Ready();
    saves::Store()->Clear();
    Check(!saves::Filled(), "nor while its files are being replaced");
    saves::Decide(saves::kServer);
    Write("0/a.sav", "first"); Write("option.sav", "o");
    Check(g_Commit() && saves::Unsent() && Send() == "option.sav:1:o 0/a.sav:5:f " && !saves::Unsent() && Send() == "nothing",
          "a save goes to the server once, the newest file first");
    // The server is away for a while: six saves of 1 MB, and only 4 MB of room
    for (char c = '0'; c < '6'; ++c) { Write((std::string(1, c) + "/game_data.sav").c_str(), mb(1, c)); g_Commit(); }
    const std::string one = Send(), two = Send();
    Check(one.starts_with("5/game_data.sav:1048576:5 4/game_data.sav:1048576:4 3/"), "too much for one round: the newest go first");
    Check(two.find("0/game_data.sav:1048576:0") != std::string::npos && two.find("5/") == std::string::npos && !saves::Unsent(), "the rest follows by itself");
    int files = 0;
    for (char c = '0'; c < '6'; ++c) files += (one + two).find(std::string(1, c) + "/game_data.sav") != std::string::npos;
    Check(files == 6 && Send() == "nothing", "and nothing is left out");
    // Not kept, then something newer
    Write("0/a.sav", "old"); g_Commit();
    Check(Send(false) == "0/a.sav:3:o " && saves::Unsent(), "what the server couldn't keep is still waiting");
    Write("0/a.sav", "newer"); Write("1/a.sav", "x"); g_Commit();
    Check(Send() == "1/a.sav:1:x 0/a.sav:5:n ", "it is sent as it is now, not as it was");
    // The game writes while the rest is read
    for (char c = '0'; c < '6'; ++c) Write((std::string(1, c) + "/game_data.sav").c_str(), mb(1, c));
    g_Commit();
    Send();
    g_WhileReading = [] { Write("0/game_data.sav", "half"); };
    Check(Send() == "nothing" && saves::Unsent(), "no halves: while the game writes, nothing is sent");
    Write("0/game_data.sav", "whole"); g_Commit();
    const std::string last = Send();
    Check(last.starts_with("0/game_data.sav:5:w ") && !saves::Unsent(), "and afterwards the whole ones are");
    Write("big.sav", mb(5, 'b')); g_Commit();
    Check(Send() == "nothing" && !saves::Unsent(), "one that is too big for any round doesn't stop the others");
    return g_Fails != 0;
}
