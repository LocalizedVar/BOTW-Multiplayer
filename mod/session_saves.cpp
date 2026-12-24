#include "session_saves.hpp"
#include "base/files.hpp"
#include "base/log.hpp"
#include "base/thread.hpp"
#include "ui/text_util.hpp"

namespace saves {
namespace {

constexpr const char* kFolder = "sd:/BOTW Multiplayer/session";
constexpr const char* kWhich = "sd:/BOTW Multiplayer/session/which.txt";
constexpr unsigned kNames = mp::kMaxSaveFiles;
constexpr size_t kRoom = 4u << 20;                         // one save of the game is about 1.2 MB
using Name = ui::Str<64>;

std::atomic<uint32_t> g_Whose{kUndecided};
std::atomic<bool> g_Filled{false}, g_Unsent{false}, g_Uploading{false};
char g_Which = '1';                                        // two folders by turns: the last session's stays until the next but one

struct Names {
    Name all[kNames];
    unsigned count = 0;
    bool Add(const char* n) {
        for (unsigned i = 0; i < count; ++i) if (ui::Eq(all[i].s, n)) return true;
        if (count == kNames) return false;
        all[count++].Clear().Add(n);
        return true;
    }
};
std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;
Names g_Written;                                           // by the game, and not in g_Copy yet

// What goes to the server is a copy in memory, so that the game can write its files again meanwhile.
struct { Name name; size_t at, size; } g_Copy[kNames];
unsigned g_Copies = 0, g_Next = 0;
alignas(16) uint8_t g_Memory[kRoom];

ui::Str<128> PathOf(const char* name) { ui::Str<128> p; p.Add(kFolder).Ch('/').Ch(g_Which).Ch('/').Add(name); return p; }

bool Redirect(const char* path, base::FileUse use, char (&other)[128]) {
    if (!ui::StartsWith(path, "save:/")) return false;
    if (g_Whose == kUndecided) {
        if (use == base::FileUse::Look) return false;      // the game's main thread, right at the start: it must not wait
        base::Log("saves: %s has to wait", path);
        while (g_Whose == kUndecided) base::Sleep(20);
    }
    if (g_Whose != kServer) return false;
    const char* name = path + 6;
    if ((use == base::FileUse::Write || use == base::FileUse::Create) && mp::GoodSaveName(name)) {
        mp::Lock l(g_Busy);
        if (!g_Written.Add(name)) base::Log("saves: too many files, %s stays here", name);
    }
    const auto p = PathOf(name);
    unsigned i = 0;
    for (; i <= p.n; ++i) other[i] = p.s[i];
    return true;
}

// The game's saving thread, once all files of a save are written.
bool Commit() {
    if (g_Whose != kServer) return false;
    for (int i = 0; i < 500 && g_Uploading; ++i) base::Sleep(20);
    if (g_Uploading) { base::Log("saves: the last one is still on its way, this one goes with the next"); return true; }
    static Names s_All;                                    // and what couldn't be sent before
    s_All.count = 0;
    for (unsigned i = 0; i < g_Copies; ++i) s_All.Add(g_Copy[i].name.s);
    { mp::Lock l(g_Busy); for (unsigned i = 0; i < g_Written.count; ++i) s_All.Add(g_Written.all[i].s); g_Written.count = 0; }
    g_Unsent = false;                                      // the client keeps its hands off g_Copy
    size_t used = 0;
    g_Copies = 0;
    for (unsigned i = 0; i < s_All.count; ++i) {
        size_t n = 0;
        if (!base::ReadWhole(PathOf(s_All.all[i].s).s, g_Memory + used, kRoom - used, n) || n == kRoom - used) {
            base::Log("saves: %s can't be read again", s_All.all[i].s);
            continue;
        }
        g_Copy[g_Copies].name = s_All.all[i];
        g_Copy[g_Copies].at = used;
        g_Copy[g_Copies++].size = n;
        used += n;
    }
    base::Log("saves: %u files, %u bytes for the server", g_Copies, static_cast<unsigned>(used));
    g_Unsent = g_Copies != 0;
    return true;
}

class SessionStore final : public mp::SaveStore {
public:
    void Clear() override {
        base::MakeFolder("sd:/BOTW Multiplayer");
        base::MakeFolder(kFolder);
        char last = 0;
        size_t n = 0;
        base::ReadWhole(kWhich, &last, 1, n);
        g_Which = n && last == '1' ? '2' : '1';
        base::WriteWhole(kWhich, &g_Which, 1);
        ui::Str<128> f;
        f.Add(kFolder).Ch('/').Ch(g_Which);
        base::DeleteFolder(f.s);
        base::MakeFolder(f.s);
    }
    bool Put(const char* file, size_t at, const uint8_t* data, size_t size, size_t whole) override {
        if (at + size > kRoom) return false;               // the memory is free: nothing can have been saved yet
        for (size_t i = 0; i < size; ++i) g_Memory[at + i] = data[i];
        if (at + size < whole) return true;
        const auto path = PathOf(file);
        auto folder = path;
        for (unsigned i = folder.n; i-- > 0;) if (folder.s[i] == '/') { folder.s[i] = 0; break; }
        base::MakeFolder(folder.s);
        return base::WriteWhole(path.s, g_Memory, whole);
    }
    void Ready() override { g_Filled = true; }
    bool Changed() override {
        if (!g_Unsent || g_Uploading.exchange(true)) return false;
        if (!g_Unsent) { g_Uploading = false; return false; }      // Commit() has begun in between
        g_Next = 0;
        return true;
    }
    bool Next(char (&file)[64], size_t& size) override {
        if (g_Next == g_Copies) return false;
        const auto& c = g_Copy[g_Next++];
        for (unsigned i = 0; i < 64; ++i) file[i] = c.name.s[i];
        size = c.size;
        return true;
    }
    size_t Get(size_t at, uint8_t* to, size_t most) override {
        const auto& c = g_Copy[g_Next - 1];
        const size_t n = most < c.size - at ? most : c.size - at;
        for (size_t i = 0; i < n; ++i) to[i] = g_Memory[c.at + at + i];
        return n;
    }
    void Done(bool kept) override {
        if (kept) { g_Copies = 0; g_Unsent = false; }
        g_Uploading = false;
    }
};
SessionStore g_Store;

}  // namespace

void Start() { base::RedirectFiles(Redirect, Commit); }
void Decide(Whose whose) { g_Whose = whose; base::Log("saves: %s", whose == kServer ? "the server's" : "the player's own"); }
Whose Decided() { return static_cast<Whose>(g_Whose.load()); }
bool Filled() { return g_Filled; }
bool Unsent() { return g_Unsent; }
mp::SaveStore* Store() { return &g_Store; }

}  // namespace saves
