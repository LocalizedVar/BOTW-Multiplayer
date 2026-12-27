// BOTW Multiplayer, the mod. Here: joining a server before the title screen, messages, and what is drawn.
//
//   join_menu       the screen before the title
//   session_saves   whose save the game uses: the player's own, or the one the server keeps
//   players         the others, as Link
//   shared_world    what is taken, broken or killed is gone for all; with enemies, loose (things that lie around) and news (what waits for the game)
//   shared_chests   chests others have opened
//   discoveries     shrines and towers others have found
//   fights          players against each other
//   help            who loses the last heart near a friend can be helped up
//   together        the same time and weather for all, and going to another player
//   addons          a board, a countdown and items, from plugins of the server
//   console         D-Pad down and A: settings, and who is here
//   comfort         what those settings do: skipping cutscenes, faster text
#include "addons.hpp"
#include "base/files.hpp"
#include "base/hook.hpp"
#include "base/log.hpp"
#include "base/pad.hpp"
#include "base/screen.hpp"
#include "base/system.hpp"
#include "base/thread.hpp"
#include "botw/world.hpp"
#include "client/client.hpp"
#include "comfort.hpp"
#include "console.hpp"
#include "dev/remote.hpp"
#include "discoveries.hpp"
#include "fights.hpp"
#include "folder.hpp"
#include "help.hpp"
#include "join_menu.hpp"
#include "players.hpp"
#include "session_saves.hpp"
#include "shared_chests.hpp"
#include "shared_world.hpp"
#include "together.hpp"
#include "ui/game_font.hpp"
#include "version.hpp"

namespace {

constexpr const char* kFile = MOD_FOLDER "/connect.txt";

mp::Client g_Client;
JoinMenu g_Menu;
Console g_Console;
ui::Canvas g_Canvas;
std::atomic<bool> g_Go{false}, g_Running{false};           // the client's thread
bool g_AtOnce = false, g_Closed = false, g_Cancelled = false;              // the menu's
ui::Str<64> g_Password;                                    // from connect.txt

// ---- connect.txt -----------------------------------------------------------

void ReadChoice() {
    static char text[1024];
    size_t size = 0;
    auto& c = g_Menu.choice;
    c.address.Add("127.0.0.1"); c.port.Num(mp::kDefaultPort); c.player.Add("Link");
    if (!base::ReadWhole(kFile, text, sizeof(text), size)) return;
    mp::EachSetting(text, size, [&](const char* key, const char* value) {
        if (ui::Eq(key, "server")) c.address.Clear().Add(value);
        else if (ui::Eq(key, "port")) c.port.Clear().Add(value);
        else if (ui::Eq(key, "player")) c.player.Clear().Add(value);
        else if (ui::Eq(key, "password")) g_Password.Clear().Add(value);  // only if the player has put it there
        else if (ui::Eq(key, "join")) g_AtOnce = ui::Eq(value, "always");
    });
}

void WriteChoice() {
    const auto& c = g_Menu.choice;
    ui::Str<512> t;
    t.Add("server=").Add(c.address.s).Add("\nport=").Add(c.port.s).Add("\nplayer=").Add(c.player.s);
    t.Add("\njoin=").Add(g_AtOnce ? "always" : "ask");
    if (g_Password.n) t.Add("\npassword=").Add(g_Password.s);
    t.Ch('\n');
    base::MakeFolder(MOD_FOLDER);
    base::WriteWhole(kFile, t.s, t.n);
}

// ---- messages --------------------------------------------------------------

std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;
struct { ui::Str<256> text; uint64_t until; } g_Lines[4];  // the newest is the last

void Show(const char* text) {
    mp::Lock l(g_Busy);
    for (int i = 0; i < 3; ++i) g_Lines[i] = g_Lines[i + 1];
    g_Lines[3].text.Clear().Add(text);
    g_Lines[3].until = base::Ticks() + 6 * base::kTicksPerSecond;
}

void DrawLines(ui::Canvas& c) {
    mp::Lock l(g_Busy);
    const uint64_t now = base::Ticks();
    float y = 150;                                         // below the hearts and the buttons
    for (const auto& line : g_Lines) {
        if (line.until <= now) continue;
        const float left = static_cast<float>(line.until - now) / static_cast<float>(base::kTicksPerSecond), a = left < 1 ? left : 1;
        const float w = c.Width(c.fonts->body, line.text.s, 24);
        c.RectH(30, y, (w < 900 ? w : 900) + 40, 34, {0, 0, 0, 0.65f * a}, {0, 0, 0, 0.35f * a});
        c.TextFit(c.fonts->body, 46, y + 3, 24, 900, line.text.s, ui::Alpha(ui::Pal::kText, a));
        y += 38;
    }
}

// ---- joining ---------------------------------------------------------------

void ClientThread(void*) {
    for (;; base::Sleep(20)) {
        if (!g_Go) continue;
        g_Client.Run();
        g_Go = false;
        g_Running = false;
    }
}

void Join() {
    static bool s_Thread = false;
    if (!s_Thread) s_Thread = base::StartThread(ClientThread, nullptr, "Multiplayer");
    auto& c = g_Menu.choice;
    unsigned port = 0;
    for (const char* p = c.port.s; *p; ++p) port = port * 10 + static_cast<unsigned>(*p - '0');
    // What was typed before is kept for the same player there, if the server hasn't called it wrong: it may only have been full.
    auto& s = g_Client.setup;
    const bool same = ui::Eq(s.address, c.address.s) && ui::Eq(s.player, c.player.s) && s.port == port;
    if (g_Password.n || !same) g_Client.GivePassword(g_Password.s);
    mp::Copy(g_Client.setup.address, c.address.s);
    mp::Copy(g_Client.setup.player, c.player.s);
    g_Client.setup.port = static_cast<uint16_t>(port);
    g_Client.Prepare();
    saves::Joining();
    g_Cancelled = false;
    WriteChoice();
    if (!s_Thread) { g_Client.Fail("This couldn't be started. Please restart the game."); return; }
    base::Log("joining %s, port %u, as %s", c.address.s, port, c.player.s);
    g_Running = true;
    g_Go = true;
}

// The game goes on once it is clear whose saves it uses.
void Menu() {
    static bool s_Open = false;
    if (!s_Open) { s_Open = true; ReadChoice(); g_Console.Load(); g_Menu.Open(g_AtOnce); }
    base::pad::HideAll(16);
    const mp::State state = g_Client.Now();
    const bool in = g_Running && state == mp::State::Online, theirs = g_Client.SavesOnServer();
    char why[mp::kMaxText + 1];
    g_Client.Why(why);
    switch (g_Menu.Tick(ui::ReadPad(), state, g_Running, in, g_Client.Known(), why)) {
        case JoinMenu::Wish::Join: Join(); break;
        case JoinMenu::Wish::Cancel: g_Client.Stop(); g_Cancelled = true; break;
        case JoinMenu::Wish::Password: g_Client.GivePassword(g_Menu.Typed()); break;
        case JoinMenu::Wish::Alone: g_Client.Stop(); saves::Decide(saves::kOwn); g_Closed = true; return;
        case JoinMenu::Wish::None: break;
    }
    if (in && !g_Cancelled && (!theirs || saves::Filled())) {
        saves::Decide(theirs ? saves::kServer : saves::kOwn);
        g_Closed = true;
        return;
    }
    g_Menu.Draw(g_Canvas);
}

// With the saves on the server: a player shouldn't end the game before it has the last one.
void WatchSaves() {
    static uint64_t s_Since = 0;
    static bool s_Told = false;
    if (g_Client.Now() == mp::State::Refused) return;      // it has said so itself, and nothing is sent any more
    if (!saves::Unsent()) {
        if (s_Told) Show("Your save is on the server now");
        s_Told = false;
        s_Since = 0;
    } else if (!s_Since) s_Since = base::Ticks();
    else if (!s_Told && base::Ticks() - s_Since > 20 * base::kTicksPerSecond) {
        s_Told = true;
        Show("Your last save hasn't reached the server yet. It is sent as soon as possible");
    }
}

void OnFrame(base::screen::Size) {
    static unsigned s_Waited = 0;
    if (!ui::LoadFont()) {                                 // without letters there is no menu: play alone rather than not at all
        if (++s_Waited > 900 && !g_Closed) { g_Closed = true; saves::Decide(saves::kOwn); }
        return;
    }
    g_Canvas.Begin(ui::GameFont());
    if (!g_Closed) Menu();
    if (g_Closed) {
        if (!g_Console.IsOpen()) { addons::Draw(g_Canvas); players::DrawNames(g_Canvas); help::Draw(g_Canvas); }
        g_Console.Tick(g_Canvas, g_Client, shared_world::Rules());
        WatchSaves();
        DrawLines(g_Canvas);
    }
    base::screen::Draw(g_Canvas.Data(), g_Canvas.Count());
}

}  // namespace

void ModMain() {
    mp::Copy(g_Client.setup.project, "Multiplayer " MOD_VERSION);
    g_Client.setup.say = [](const char* line) { base::Log("%s", line); };
    g_Client.setup.show = Show;
    g_Client.setup.saves = saves::Store();
    base::StartFiles();
    saves::Start();
    base::pad::Start();
    base::screen::Start();
    base::screen::OnFrame(OnFrame);
    botw::StartWorld();
    botw::HoldStart([] { return saves::Decided() == saves::kUndecided; });
    players::Start(g_Client);
    shared_chests::Start(g_Client, Show);
    shared_world::Start(g_Client);
    discoveries::Start(g_Client, Show);
    fights::Start(g_Client, Show);
    help::Start(g_Client, Show);
    together::Start(g_Client, Show);
    addons::Start(g_Client, Show);
    comfort::Start();
    dev::StartRemote();
    base::Log("%s started, %u hooks set, %u failed", MOD_VERSION, base::HookCount(), base::HooksFailed());
}
