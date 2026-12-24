#include "shared_chests.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "botw/chests.hpp"
#include "botw/items.hpp"
#include "botw/world.hpp"
#include "ui/text_util.hpp"

namespace shared_chests {
namespace {

// All that others have opened, for as long as the game runs: a save from before may be loaded at any time, and then they are closed again.
struct Theirs {
    char chest[mp::kMaxChest], item[mp::kMaxThing], who[mp::kMaxName + 1];
    uint32_t number;                                       // the one at the end of its name
    uint64_t next;                                         // when to look at it again
    uint8_t tries;
    bool given, told;
};
constexpr unsigned kMost = 2048;                           // the game has about 1700
Theirs g_All[kMost];
std::atomic<unsigned> g_Count{0};                          // only the client's thread adds, only the game's looks at what is there

mp::Client* g_Client = nullptr;
void (*g_Show)(const char*) = nullptr;

constexpr struct { const char *item, *name; } kNames[] = {
#include "item_names.inc"
};
const char* NameOf(const char* item) {
    for (const auto& n : kNames) if (ui::Eq(n.item, item)) return n.name;
    return item;
}

template <size_t N> void Copy(char (&to)[N], const char* from) { size_t i = 0; for (; from[i] && i + 1 < N; ++i) to[i] = from[i]; to[i] = 0; }

void OnTheirs(const char* chest, const char* item, const char* who) {      // on the client's thread
    uint32_t number = 0;
    for (const char* p = chest; *p; ++p) number = *p >= '0' && *p <= '9' ? number * 10 + static_cast<uint32_t>(*p - '0') : 0;
    const unsigned n = g_Count;
    for (unsigned i = 0; i < n; ++i) if (g_All[i].number == number && ui::Eq(g_All[i].chest, chest)) return;       // told again after a lost connection
    if (n == kMost) return;
    Theirs& t = g_All[n];
    Copy(t.chest, chest);
    Copy(t.item, item);
    Copy(t.who, who);
    t.number = number;
    g_Count = n + 1;
}

void OnOurs(const char* chest, const char* item) { g_Client->Opened(chest, item); }

void Open(Theirs& t, uint64_t now) {
    static uint64_t s_NextGift = 0;
    if (t.item[0] && !t.given) {
        if (now < s_NextGift) return;                      // one after the other: the game shows some things when they are new
        s_NextGift = now + base::kTicksPerSecond / 2;
        const botw::Gave gave = botw::GiveLink(t.item);
        ui::Str<200> line;
        if (gave == botw::Gave::NoRoom) {                  // so that nothing is lost it stays closed until there is
            if (!t.told) g_Show(line.Add(t.who).Add(" opened a chest, but you have no room for: ").Add(NameOf(t.item)).s);
            t.told = true;
        }
        if (gave != botw::Gave::Yes) { t.next = now + 10 * base::kTicksPerSecond; return; }
        t.given = true;
        g_Show(line.Add(t.who).Add(" opened a chest. You got: ").Add(NameOf(t.item)).s);
    }
    botw::OpenChest(t.chest);
    base::Log("chest %s of %s, with %s", t.chest, t.who, t.item[0] ? t.item : "nothing for us");
    // It takes the game a few frames to keep that. A name it doesn't know stays closed for ever.
    t.next = ++t.tries < 3 ? now + 3 * base::kTicksPerSecond : ~0ull;
}

void OnFrame() {
    static unsigned s_At = 0, s_Known = 0;
    botw::Matrix link;
    const unsigned n = g_Count;
    if (!n || !botw::Link(link)) return;
    if (n != s_Known) { s_At = s_Known; s_Known = n; }     // the new ones first
    const uint64_t now = base::Ticks();
    for (unsigned i = 0; i < 8 && i < n; ++i) {
        Theirs& t = g_All[s_At];
        s_At = (s_At + 1) % n;
        if (now < t.next) continue;
        if (botw::ChestOpened(t.chest)) { t.given = t.told = false; t.tries = 0; }
        else Open(t, now);
    }
}

}  // namespace

void Start(mp::Client& client, void (*show)(const char*)) {
    g_Client = &client;
    g_Show = show;
    client.setup.opened = OnTheirs;
    botw::StartChests(OnOurs);
    botw::OnFrame(OnFrame);
}

}  // namespace shared_chests
