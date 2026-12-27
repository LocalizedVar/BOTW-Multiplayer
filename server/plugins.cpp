#include "plugins.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include "config.hpp"
#include "plugin.h"

namespace mp {
namespace {

#ifdef _WIN32
using Library = HMODULE;
bool IsLibrary(const std::filesystem::path& file) { return _wcsicmp(file.extension().c_str(), L".dll") == 0; }
Library Open(const std::filesystem::path& file) { return LoadLibraryW(file.c_str()); }
std::string WhyNot() { return "Windows can't load it, error " + std::to_string(GetLastError()); }
void* Function(Library l, const char* name) { return reinterpret_cast<void*>(GetProcAddress(l, name)); }
void Close(Library l) { FreeLibrary(l); }
#else
using Library = void*;
bool IsLibrary(const std::filesystem::path& file) { return file.extension() == ".so"; }
Library Open(const std::filesystem::path& file) { return dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL); }
std::string WhyNot() { const char* why = dlerror(); return std::string("Linux can't load it, ") + (why ? why : "and doesn't say why"); }
void* Function(Library l, const char* name) { return dlsym(l, name); }
void Close(Library l) { dlclose(l); }
#endif

}  // namespace

struct Plugins::Plugin {
    Library dll = nullptr;
    std::string file, folder;                              // UTF-8, for people and plugins
    std::filesystem::path home;                            // the folder
    std::unique_ptr<Config> config;                        // made when it is first asked for
    MpPlugin does{};
    std::string Name() const { return does.name ? does.name : file; }
};

namespace {

Server* g_Server = nullptr;
std::function<void(const std::string&)> g_Say;

Plugins::Plugin& Of(void* self) { return *static_cast<Plugins::Plugin*>(self); }

void Log(void* self, const char* line) { g_Say("[" + Of(self).Name() + "] " + line); }
const char* Setting(void* self, const char* key, const char* usual) {
    Plugins::Plugin& p = Of(self);
    if (!p.config) p.config = std::make_unique<Config>(p.home / "config.cfg");
    return p.config->Text(key, usual).c_str();
}
const char* Folder(void* self) {
    std::error_code e;
    std::filesystem::create_directories(Of(self).home, e);
    return Of(self).folder.c_str();
}
int Players(uint32_t* numbers, int most) {
    const auto all = g_Server->Numbers();
    const int n = std::min(most, static_cast<int>(all.size()));
    for (int i = 0; i < n; ++i) numbers[i] = all[static_cast<size_t>(i)];
    return n;
}
const char* PlayerName(uint32_t player) { const std::string* s = g_Server->NameOf(player); return s ? s->c_str() : nullptr; }
MpPlace Give(const Place& p) {
    MpPlace m{};
    static_assert(sizeof(m.map) == sizeof(p.map));
    memcpy(m.map, p.map, sizeof(m.map));
    m.x = p.x; m.y = p.y; m.z = p.z; m.turn = p.turn; m.motion = p.motion;
    return m;
}
int PlayerPlace(uint32_t player, MpPlace* out) {
    const Place* p = g_Server->PlaceOf(player);
    if (p) *out = Give(*p);
    return p != nullptr;
}
void Say(uint32_t player, const char* text) { g_Server->Say(player, text); }
void Kick(uint32_t player, const char* why) { g_Server->Kick(player, why); }
void SendTo(uint32_t player, const char* channel, const void* data, uint32_t size) { g_Server->Send(player, channel, data, size); }

const MpServer kServer = {MP_PLUGIN_API, Log, Setting, Folder, Players, PlayerName, PlayerPlace, Say, Kick, SendTo};

}  // namespace

Plugins::Plugins(Server& server, std::filesystem::path folder, std::function<void(const std::string&)> say) : m_Folder(std::move(folder)) {
    g_Server = &server;
    g_Say = std::move(say);
    server.Listen(this);
}

Plugins::~Plugins() {
    for (auto i = m_All.rbegin(); i != m_All.rend(); ++i) { if ((*i)->does.unload) (*i)->does.unload(); Close((*i)->dll); }
    g_Server->Listen(nullptr);
}

size_t Plugins::Load() {
    std::error_code e;
    std::filesystem::create_directories(m_Folder, e);
    std::vector<std::filesystem::path> files;
    for (const auto& f : std::filesystem::directory_iterator(m_Folder, e))
        if (f.is_regular_file(e) && IsLibrary(f.path())) files.push_back(f.path());
    std::sort(files.begin(), files.end());                 // always the same order
    for (const auto& file : files) {
        auto p = std::make_unique<Plugin>();
        p->file = Utf8(file.stem());
        p->home = m_Folder / file.stem();
        p->folder = Utf8(p->home);
        p->does.self = p.get();
        p->dll = Open(std::filesystem::absolute(file, e));
        if (!p->dll) { g_Say("plugin " + p->file + ": " + WhyNot()); continue; }
        const auto load = reinterpret_cast<MpPluginLoadFunction>(Function(p->dll, "MpPluginLoad"));
        const bool fine = load && load(&kServer, &p->does);
        p->does.self = p.get();                            // in case it cleared everything
        if (!fine) { g_Say("plugin " + p->file + (load ? ": doesn't want to run" : ": this is no server plugin")); Close(p->dll); continue; }
        g_Say("plugin " + p->Name() + " " + (p->does.version ? p->does.version : ""));
        m_All.push_back(std::move(p));
    }
    return m_All.size();
}

void Plugins::Tick(uint32_t ms) { for (const auto& p : m_All) if (p->does.tick) p->does.tick(ms); }
bool Plugins::Joining(const std::string& player, const std::string& address, std::string& why) {
    for (const auto& p : m_All) {
        char text[256];
        snprintf(text, sizeof(text), "%s", why.c_str());
        if (!p->does.joining || p->does.joining(player.c_str(), address.c_str(), text, sizeof(text))) continue;
        text[sizeof(text) - 1] = 0;
        why = text;
        return false;
    }
    return true;
}
void Plugins::Joined(uint32_t n) { for (const auto& p : m_All) if (p->does.joined) p->does.joined(n); }
void Plugins::Left(uint32_t n) { for (const auto& p : m_All) if (p->does.left) p->does.left(n); }
bool Plugins::Moved(uint32_t n, const Place& at) {
    const MpPlace m = Give(at);
    for (const auto& p : m_All) if (p->does.moved && !p->does.moved(n, &m)) return false;
    return true;
}
void Plugins::Message(uint32_t n, const char* channel, const uint8_t* data, size_t size) {
    for (const auto& p : m_All) if (p->does.message) p->does.message(n, channel, data, static_cast<uint32_t>(size));
}
bool Plugins::Opened(uint32_t n, const char* chest, const char* item) {
    for (const auto& p : m_All) if (p->does.opened && !p->does.opened(n, chest, item)) return false;
    return true;
}
bool Plugins::Saving(uint32_t n, const std::string& file, const std::string& content) {
    for (const auto& p : m_All) if (p->does.saving && !p->does.saving(n, file.c_str(), content.data(), static_cast<uint32_t>(content.size()))) return false;
    return true;
}

}  // namespace mp
