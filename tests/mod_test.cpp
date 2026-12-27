// Parts of the mod without a game: finds.hpp, the join screen (join_menu.cpp), and the saves of a session (session_saves.cpp), with the files in memory.
// Needs the ModdingSDK, for its names of things.
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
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
static std::string g_Emptied;                              // the folders: "1", "2"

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
void DeleteFolder(const char* path) { g_Emptied += std::string(path).substr(std::string(path).size() - 1); }
void RedirectFiles(RedirectFunction redirect, CommitFunction commit) { g_Redirect = redirect; g_Commit = commit; }
}  // namespace base

#include "mod/finds.hpp"
#include "mod/join_menu.cpp"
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

static void FindsInAGame() {                               // mod/finds.hpp
    Finds finds;
    std::set<int> save{3, 121}, told;
    std::string said;
    int puts = 0;
    bool open = true;                                      // the others' may be put there
    const auto round = [&](int rounds) {
        for (int i = 0; i < rounds * 28; ++i)
            finds.Frame(open, [&](uint8_t w) { return save.contains(w); }, [&](uint8_t w) { ++puts; return w != 9 && save.insert(w).second; },
                        [&](uint8_t w) { return told.insert(w).second; }, [&](const char* t) { said += std::string(t) + ";"; });
    };
    round(2);
    Check(told.empty(), "what a save has when it is loaded is no news");
    save.insert(5);
    round(1);
    Check(told == std::set<int>{5}, "a shrine found while playing is");
    open = false;
    finds.Heard(7, "Zelda");
    finds.Heard(122, "");
    finds.Heard(8, "");
    finds.Heard(9, "");
    finds.Heard(3, "");
    finds.Heard(127, "Zelda");
    round(2);
    Check(!puts, "nothing is put into a save before the first tower");
    open = true;
    round(10);
    Check(save == std::set<int>{3, 5, 7, 8, 121, 122} && puts == 3 + 5 && told.size() == 1, "then all of the others', and what isn't there is given up");
    Check(said == "Zelda has found a shrine. It is on your map;On your map from the others: 1 shrine and 1 tower;", "and the player reads of it");
    save = {3};
    finds.Loaded();
    round(3);
    Check(save == std::set<int>{3, 7, 8, 122} && told.size() == 1 && said.size() < 110, "with an older save they come again, without a word");
}

static void JoinScreen() {
    using Wish = JoinMenu::Wish;
    using mp::State;
    JoinMenu menu;
    menu.choice.address.Add("127.0.0.1");
    menu.choice.port.Add("26190");
    menu.choice.player.Add("Zelda");
    menu.Open(false);
    const char* why = "";
    bool known = true;
    const auto tick = [&](State s, const char* keys = "") {           // presses them one after the other: + a b >
        Wish last = menu.Tick({}, s, false, false, known, why);
        for (; *keys; ++keys) {
            ui::Pad p{};
            (*keys == '+' ? p.plus : *keys == 'a' ? p.a : *keys == 'b' ? p.b : p.right) = true;
            last = menu.Tick(p, s, false, false, known, why);
            if (keys[1]) menu.Tick({}, s, false, false, known, why);
        }
        return last;
    };
    Check(tick(State::Offline, "+") == Wish::Join && tick(State::Connecting) == Wish::None, "joining");
    tick(State::NeedsPassword);
    Check(tick(State::NeedsPassword, "+") == Wish::None, "no password is none");
    Check(tick(State::NeedsPassword, "a+") == Wish::Password && ui::Eq(menu.Typed(), "q"), "the password is typed");
    Check(tick(State::Connecting, "a+") == Wish::None, "and isn't asked for again while the server looks at it");
    tick(State::NeedsPassword);
    Check(tick(State::NeedsPassword, ">a+") == Wish::Password && ui::Eq(menu.Typed(), "w"), "after a wrong one it is");
    why = "Full";
    tick(State::Refused);
    Check(tick(State::Refused, "+") == Wish::Join, "refused: back at the form");
    Check(tick(State::Connecting, "b") == Wish::Cancel && tick(State::Offline, "+") == Wish::Join, "cancelled, too");
    known = false;
    tick(State::NeedsPassword);
    Check(tick(State::NeedsPassword, "a+") == Wish::None && tick(State::NeedsPassword, ">a+") == Wish::None,
          "a new password is typed twice, here not the same");
    Check(tick(State::NeedsPassword, "a+") == Wish::None && tick(State::NeedsPassword, "a+") == Wish::Password, "and once more");
    menu.choice.port.Clear().Add("70000");
    menu.Open(false);
    Check(tick(State::Offline, "+") == Wish::None, "a port that doesn't exist");
}

static void Folders() {                                    // of a session
    const auto start = [](int tries, bool arrives) {       // the game is started, and joins
        saves::g_Which = 0;
        g_Emptied.clear();
        for (int i = 0; i < tries; ++i) saves::Store()->Clear();
        if (arrives) saves::Store()->Ready();
        return g_Emptied;
    };
    Check(start(1, true) == "1" && start(1, true) == "2" && start(1, true) == "1", "each session has the folder of the last but one");
    Check(start(3, false) == "222" && start(2, true) == "22", "however often the save begins to arrive, the last session's folder stays");
}

int main() {
    FindsInAGame();
    JoinScreen();
    Folders();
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
    // The game begins to write just before the client takes the rest
    for (char c = '0'; c < '6'; ++c) Write((std::string(1, c) + "/game_data.sav").c_str(), mb(1, c));
    g_Commit();
    Send();
    Write("5/game_data.sav", "half");
    Check(Send() == "nothing" && saves::Unsent(), "nor when it has begun just before");
    Write("5/game_data.sav", "whole"); g_Commit();
    const std::string both = Send();
    Check(both.starts_with("5/game_data.sav:5:w ") && both.find("0/game_data.sav:1048576:0") != std::string::npos && !saves::Unsent(), "then all of it goes");
    Write("big.sav", mb(5, 'b')); g_Commit();
    Check(Send() == "nothing" && !saves::Unsent(), "one that is too big for any round doesn't stop the others");
    return g_Fails != 0;
}
