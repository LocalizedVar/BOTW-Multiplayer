// The smallest mod that uses the MultiplayerSDK: the game says hello to a server and stays connected.
// It changes nothing in the game. What happens is in Eden's log.
#include "base/files.hpp"
#include "base/hook.hpp"
#include "base/log.hpp"
#include "base/screen.hpp"
#include "base/thread.hpp"
#include "client/client.hpp"

namespace {

constexpr const char* kFolder = "sd:/BOTW Multiplayer";
constexpr const char* kFile = "sd:/BOTW Multiplayer/connect.txt";
mp::Client g_Client;
unsigned g_Frames = 0;
uint32_t g_Pongs = 0;

template <size_t N> void Copy(char (&to)[N], const char* from, size_t n) {
    size_t i = 0;
    for (; i < n && i + 1 < N; ++i) to[i] = from[i];
    to[i] = 0;
}

bool Is(const char* s, size_t n, const char* key) {
    size_t i = 0;
    for (; i < n && key[i]; ++i) if (s[i] != key[i]) return false;
    return i == n && !key[i];
}

// "server=", "port=", "player=", one per line. Without the file one is made, to be filled in.
void ReadSetup() {
    static char text[1024];
    size_t size = 0;
    if (!base::ReadWhole(kFile, text, sizeof(text), size)) {
        constexpr char kFirst[] = "server=127.0.0.1\nport=26190\nplayer=Link\n";
        base::MakeFolder(kFolder);
        base::WriteWhole(kFile, kFirst, sizeof(kFirst) - 1);
        return;
    }
    for (size_t i = 0; i < size;) {
        size_t end = i, equals = 0;
        for (; end < size && text[end] != '\n' && text[end] != '\r'; ++end) if (text[end] == '=' && !equals) equals = end;
        if (equals) {
            const char* value = text + equals + 1;
            const size_t n = end - equals - 1;
            if (Is(text + i, equals - i, "server")) Copy(g_Client.setup.address, value, n);
            else if (Is(text + i, equals - i, "player")) Copy(g_Client.setup.player, value, n);
            else if (Is(text + i, equals - i, "port")) {
                unsigned v = 0;
                for (size_t k = 0; k < n && value[k] >= '0' && value[k] <= '9' && v < 65536; ++k) v = v * 10 + static_cast<unsigned>(value[k] - '0');
                if (v && v < 65536) g_Client.setup.port = static_cast<uint16_t>(v);
            }
        }
        i = end + 1;
    }
}

void Run(void*) {
    ReadSetup();
    base::Log("server %s, port %u, player %s", g_Client.setup.address, g_Client.setup.port, g_Client.setup.player);
    g_Client.Run();
}

void OnFrame(base::screen::Size) {
    ++g_Frames;
    static bool s_Started = false;
    if (!s_Started && base::FilesReady()) s_Started = base::StartThread(Run, nullptr, "Multiplayer") || g_Frames > 600;
    if (const uint32_t n = g_Client.Pongs(); n != g_Pongs) {   // the answer as the game's own thread sees it
        g_Pongs = n;
        base::Log("answer %u after %u ms, frame %u", n, g_Client.RoundTripMs(), g_Frames);
    }
}

}  // namespace

void ModMain() {
    Copy(g_Client.setup.project, "Hello 0.1.0", 11);
    g_Client.setup.say = [](const char* line) { base::Log("%s", line); };
    base::StartFiles();
    base::screen::Start();
    base::screen::OnFrame(OnFrame);
    base::Log("started, %u hooks set, %u failed", base::HookCount(), base::HooksFailed());
}
