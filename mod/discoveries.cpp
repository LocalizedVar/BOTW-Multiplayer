#include "discoveries.hpp"
#include "base/log.hpp"
#include "botw/flags.hpp"
#include "botw/save_data.hpp"
#include "botw/world.hpp"
#include "finds.hpp"
#include "shared_world.hpp"

namespace discoveries {
namespace {

mp::Client* g_Client = nullptr;
void (*g_Show)(const char*) = nullptr;
std::atomic<unsigned> g_Loads{0};                          // counted on the game's saving thread

std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;                // for g_Finds
Finds g_Finds;

struct Flag { ui::Str<32> name; explicit Flag(const char* front, int number, int digits) {
    name.Add(front);
    for (int d = digits == 3 ? 100 : 10; d; d /= 10) name.Ch(static_cast<char>('0' + number / d % 10));
} };
Flag Uncovered(int tower) { return Flag("MapTower_", tower, 2); }

bool IsHere(uint8_t what) {
    if (what >= mp::kFirstTower) return botw::GetFlag(Uncovered(what - mp::kFirstTower).name.s);
    return botw::GetNumber(Flag("Location_Dungeon", what, 3).name.s) > 0;
}
bool Put(uint8_t what) {                                   // a shrine only gets its mark: to go there at once one has to have been there
    base::Log("discoveries: %u is put on the map", what);
    if (what < mp::kFirstTower) return botw::ForceNumber(Flag("Location_Dungeon", what, 3).name.s, 1);
    const int tower = what - mp::kFirstTower;
    return botw::SetNumber(Flag("Location_MapTower", tower, 2).name.s, 1) && botw::ForceFlag(Uncovered(tower).name.s, true);
}

void OnFrame() {
    static bool s_Away = true;
    static unsigned s_Loads = 0;
    botw::Matrix link;
    if (!botw::Link(link)) { s_Away = true; return; }
    const unsigned loads = g_Loads;
    if (loads != s_Loads && !s_Away) return;               // still the world from before
    s_Away = false;
    mp::Lock l(g_Busy);
    if (loads != s_Loads) g_Finds.Loaded();
    s_Loads = loads;
    // Not before the player's own first tower: the story begins with it, and there is no map without it.
    const bool mayPut = (shared_world::Rules() & mp::kSharedDiscoveries) && botw::GetFlag(Uncovered(mp::kStoryTower).name.s);
    g_Finds.Frame(mayPut, IsHere, Put, [](uint8_t what) { return g_Client->Found(what); }, g_Show);
}

}  // namespace

void Heard(uint8_t what, const char* who) {
    mp::Lock l(g_Busy);
    g_Finds.Heard(what, who);
}

void Start(mp::Client& client, void (*show)(const char*)) {
    g_Client = &client;
    g_Show = show;
    botw::OnSaveSlot([](botw::SlotUse use, unsigned) { if (use == botw::SlotUse::Load || use == botw::SlotUse::New) ++g_Loads; });
    botw::OnFrame(OnFrame);
}

}  // namespace discoveries
