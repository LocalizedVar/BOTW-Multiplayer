#include "session_saves.hpp"
#include "base/files.hpp"
#include "base/log.hpp"
#include "base/thread.hpp"
#include "folder.hpp"
#include "ui/text_util.hpp"

namespace saves {
namespace {

constexpr const char* kFolder = MOD_FOLDER "/session";
constexpr const char* kWhich = MOD_FOLDER "/session/which.txt";
constexpr unsigned kNames = mp::kMaxSaveFiles;
constexpr size_t kRoom = 4u << 20;                         // one save of the game is about 1.2 MB
using Name = ui::Str<64>;

std::atomic<uint32_t> g_Whose{kUndecided};
std::atomic<bool> g_Filled{false}, g_Unsent{false}, g_Uploading{false};
char g_Which = 0;                                          // two folders by turns: the last session's stays until the next but one

struct Names {                                             // in the order they were added, each once
    Name all[kNames];
    unsigned count = 0;
    bool Add(const char* n) {
        for (unsigned i = 0; i < count; ++i) if (ui::Eq(all[i].s, n)) { Take(i); break; }
        if (count == kNames) return false;
        all[count++].Clear().Add(n);
        return true;
    }
    void Take(unsigned at) { for (--count; at < count; ++at) all[at] = all[at + 1]; }
};
std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;                // for these two
Names g_Written;                                           // by the game, the newest last: the server doesn't have them, and they aren't in g_Copy
unsigned g_Writes = 0;                                     // counts them
std::atomic<bool> g_Writing{false};                        // the game is in the middle of a save

// What goes to the server is a copy in memory, so that the game can write its files again meanwhile. Whoever has set g_Uploading may touch it: the
// client's thread for as long as it sends, the game's saving thread in Commit().
struct { Name name; size_t at, size; } g_Copy[kNames];
unsigned g_Copies = 0, g_Next = 0;                         // the newest file is the first
Names g_Left;                                              // there was no room for these: older than all in the copy
alignas(16) uint8_t g_Memory[kRoom];

ui::Str<128> PathOf(const char* name) { ui::Str<128> p; p.Add(kFolder).Ch('/').Ch(g_Which).Ch('/').Add(name); return p; }

bool Redirect(const char* path, base::FileUse use, char (&other)[128]) {
    if (!ui::StartsWith(path, "save:/")) return false;
    if (g_Whose == kUndecided) {
        base::Log("saves: %s is used too early", path);    // can't happen; and then the player's own is the right one
        g_Whose = kOwn;
    }
    if (g_Whose != kServer) return false;
    const char* name = path + 6;
    if ((use == base::FileUse::Write || use == base::FileUse::Create) && mp::GoodSaveName(name)) {
        mp::Lock l(g_Busy);
        g_Writing = true;
        ++g_Writes;
        if (!g_Written.Add(name)) base::Log("saves: too many files, %s stays here", name);
    }
    const auto p = PathOf(name);
    unsigned i = 0;
    for (; i <= p.n; ++i) other[i] = p.s[i];
    return true;
}

// Fills the copy with what was written, the newest first. What finds no room waits in g_Left for the next time.
void Pack(bool saved) {                                    // saved: the game has just written all of a save, and waits
    static Names s_All;
    unsigned writes;
    {
        mp::Lock l(g_Busy);
        if (g_Writing && !saved) return;
        s_All = g_Left;
        for (unsigned i = g_Copies; i-- > 0;) s_All.Add(g_Copy[i].name.s);
        for (unsigned i = 0; i < g_Written.count; ++i)
            if (!s_All.Add(g_Written.all[i].s)) base::Log("saves: too many files, %s stays here", g_Written.all[i].s);
        g_Written.count = 0;
        writes = g_Writes;
    }
    size_t used = 0;
    g_Copies = 0;
    for (unsigned i = s_All.count; i-- > 0;) {
        size_t n = 0;
        const size_t room = kRoom - used;
        const char* name = s_All.all[i].s;
        const bool read = base::ReadWhole(PathOf(name).s, g_Memory + used, room, n);
        if (read && n == room && used) continue;                          // there may be more of it
        if (read && n < room) {
            g_Copy[g_Copies].name = s_All.all[i];
            g_Copy[g_Copies].at = used;
            g_Copy[g_Copies++].size = n;
            used += n;
        } else base::Log("saves: %s can't be %s", name, read ? "sent, it is too big" : "read again");
        s_All.Take(i);
    }
    mp::Lock l(g_Busy);
    if (writes != g_Writes) {                              // the game has begun to write meanwhile: these may be halves
        for (unsigned i = g_Copies; i-- > 0;) s_All.Add(g_Copy[i].name.s);
        g_Copies = 0;
    }
    g_Left = s_All;
    base::Log("saves: %u files, %u bytes for the server%s", g_Copies, static_cast<unsigned>(used),
              g_Left.count ? "; there was no room for all, the rest follows" : "");
}

void CheckUnsent() { mp::Lock l(g_Busy); g_Unsent = g_Written.count != 0 || g_Left.count != 0; }

// The game's saving thread, once all files of a save are written.
bool Commit() {
    if (g_Whose != kServer) return false;
    constexpr int kTries = 500, kEachMs = 20;              // the game waits as long, then it goes on
    int tries = 0;
    while (g_Uploading.exchange(true) && ++tries < kTries) base::Sleep(kEachMs);
    if (tries == kTries) base::Log("saves: the last one is still on its way, this one goes with the next");
    else Pack(true);
    g_Writing = false;
    g_Unsent = true;
    if (tries < kTries) g_Uploading = false;
    return true;
}

class SessionStore final : public mp::SaveStore {
public:
    void Clear() override {
        g_Filled = false;
        base::MakeFolder(MOD_FOLDER);
        base::MakeFolder(kFolder);
        if (!g_Which) {                                    // once: a second try must not empty the other one, there may be unsent saves in it
            char last = 0;
            size_t n = 0;
            base::ReadWhole(kWhich, &last, 1, n);
            g_Which = n && last == '1' ? '2' : '1';
        }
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
    void Ready() override { base::WriteWhole(kWhich, &g_Which, 1); g_Filled = true; }          // not before: a session that never began doesn't count
    bool Changed() override {
        if (!g_Unsent || g_Uploading.exchange(true)) return false;
        if (!g_Copies) Pack(false);                        // what there was no room for
        g_Next = 0;
        if (g_Copies) return true;
        CheckUnsent();                                     // none could be read
        g_Uploading = false;
        return false;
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
        if (kept) {
            g_Copies = 0;
            CheckUnsent();
        }
        g_Uploading = false;
    }
};
SessionStore g_Store;

}  // namespace

void Start() { base::RedirectFiles(Redirect, Commit); }
void Decide(Whose whose) { g_Whose = whose; base::Log("saves: %s", whose == kServer ? "the server's" : "the player's own"); }
Whose Decided() { return static_cast<Whose>(g_Whose.load()); }
void Joining() { g_Filled = false; }
bool Filled() { return g_Filled; }
bool Unsent() { return g_Unsent; }
mp::SaveStore* Store() { return &g_Store; }

}  // namespace saves
