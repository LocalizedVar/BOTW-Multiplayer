// The shared world of the mod (shared_world, enemies, loose) without a game: its actors are a list, and what the client is told is written down.
// Needs the ModdingSDK, for its helpers. tests/game_fake/ is in place of its parts that need the game.
#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include "mod/enemies.cpp"
#include "mod/loose.cpp"
#include "mod/shared_world.cpp"
#include "mod/way.hpp"

static int g_Fails = 0;
static void Check(bool ok, const char* what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++g_Fails; }

// ---- the game ----------------------------------------------------------------

static uint64_t g_Now = 100 * base::kTicksPerSecond;
static bool g_LinkIsHere = true;
static botw::FakeActor g_Link;                             // 20 quarters of life, at 0 0 0
static std::set<std::string> g_Flags;
static std::function<void()> g_Meanwhile;                  // once, in the middle of a frame: what the client's thread does then
static void (*g_Frame)() = nullptr;
static botw::May (*g_MayOpen)(const char*) = nullptr;
static uint32_t g_Followed = 0;
static int g_InPouch = 0;
static unsigned g_Near = 1;                                // other players

namespace base { uint64_t Ticks() { return g_Now; } }
namespace botw {
Matrix Standing(float x, float y, float z, float) { Matrix m{}; m.m[0][3] = x; m.m[1][3] = y; m.m[2][3] = z; m.m[2][2] = 1; return m; }
float TurnOf(const Matrix&) { return 0; }
void OnFrame(void (*f)()) { g_Frame = f; }
bool Link(Matrix& out) { out = g_Link.at; return g_LinkIsHere; }
uintptr_t LinkActor() { return g_LinkIsHere ? Address(g_Link) : 0; }
const char* MapType() { return "MainField"; }
void AskBeforeChests(May (*f)(const char*)) { g_MayOpen = f; }
bool SetFlag(const char* name, bool) { g_Flags.insert(name); return true; }
bool GetFlag(const char* name) { return g_Flags.contains(name); }
int InPouch(const char*) { return g_InPouch; }
}  // namespace botw
namespace fights { void Struck(uint32_t, uint16_t, bool) {} }
namespace help { void HelpedUp(uint32_t) {} }
namespace discoveries { void Heard(uint8_t, const char*) {} }
namespace addons {
void Joined() {}
void Board(const char*, const mp::BoardLine*, unsigned) {}
void Countdown(const char*, unsigned) {}
void Give(const char*) {}
}  // namespace addons
namespace together {
void Joined() {}
void Time(float, bool) {}
void Moon(bool) {}
void Weather(uint8_t, uint8_t) {}
void Warp(const mp::Place&) {}
}  // namespace together
namespace players {
unsigned Near(Seen (&out)[kMostSeen]) {                    // the other one, number 7, is 3 m away. Sometimes there is an 8, too
    if (g_Meanwhile) { const auto f = std::move(g_Meanwhile); g_Meanwhile = nullptr; f(); }
    out[0] = {7, 3, 0, 0, false, true};
    out[1] = {8, 4, 0, 0, false, true};
    return g_Near;
}
bool SameMap(const mp::Place& p) { return ui::Eq(p.map, "MainField"); }
void MapHere(char (&out)[32]) { mp::Copy(out, "MainField"); }
void Follow(uint32_t n) { g_Followed = n; }
}  // namespace players

// ---- the client: what it is told ---------------------------------------------

static std::string g_Told;
static bool g_Online = true;
template <class... A> static bool Note(const char* format, A... a) {
    char t[200];
    snprintf(t, sizeof(t), format, a...);
    if (g_Online) g_Told += t;
    return g_Online;
}
static bool Told(const char* what) { return g_Told.find(what) != std::string::npos; }
static int Times(const std::string& what) {
    int n = 0;
    for (size_t at = 0; (at = g_Told.find(what, at)) != std::string::npos; ++at) ++n;
    return n;
}
namespace mp {
bool Client::Gone(const char* thing) { return Note("gone %s;", thing); }
void Client::Taken(uint32_t number) { Note("taken %u;", number); }
bool Client::Claim(const char* chest) { return Note("claim %s;", chest); }
bool Client::Mobs(const Mob* mobs, unsigned n) { for (unsigned i = 0; i < n; ++i) Note("mob %u %d;", mobs[i].number, mobs[i].life); return n != 0; }
bool Client::Hit(uint32_t mob, uint16_t lost) { return Note("hit %u -%d;", mob, lost); }
bool Client::Drop(uint32_t ours, const Thing& t) { return Note("drop %u %s %.0f %u;", ours, t.name, t.at.x, t.life); }
}  // namespace mp

static mp::Client g_Client;
static mp::WorldEvents* g_Server;                          // what comes from it

static void Frames(int n) { for (int i = 0; i < n; ++i) { g_Now += base::kTicksPerSecond / 30; g_Frame(); } }
static void Theirs(uint32_t mob, int life, bool hurt = false) {
    const mp::Mob m{mob, 2, 0, 0, 0, static_cast<uint16_t>(life), 0, hurt, "Attack"};
    g_Server->Mobs(7, &m, 1);
}
static void FramesWithTheirs(int n, uint32_t mob, int life, bool hurt = false) {
    for (int i = 0; i < n; ++i) { if (i % 3 == 0) Theirs(mob, life, hurt); Frames(1); }
}
static botw::FakeActor& Add(const char* name, uint32_t number, int life, float x) {
    botw::FakeActor& a = botw::g_Actors.emplace_back();
    a.name = name; a.number = number; a.life = life; a.at = botw::Standing(x, 0, 0, 0);
    return a;
}
static bool IsThere(const char* name) {
    for (const auto& a : botw::g_Actors) if (a.name == name) return true;
    return false;
}

// ---- the tests ---------------------------------------------------------------

static void Enemies() {
    botw::FakeActor& mob = Add("Enemy_Bokoblin_Middle", 42, 100, 2);
    Frames(5);
    Check(Told("mob 42 100;"), "an enemy nobody else has told of is ours to tell of");
    g_Told.clear();
    FramesWithTheirs(40, 42, 100);
    Check(!Told("mob 42") && mob.does == "Attack" && !botw::g_MayThink(botw::Address(mob)), "one of the other player does what it does there");
    g_Server->Hit(7, 42, 10);
    FramesWithTheirs(10, 42, 90);
    Check(mob.life == 90, "a blow of theirs is counted once");
    g_Meanwhile = [] { g_Now += 100; g_Server->Hit(7, 42, 10); Theirs(42, 80); };
    FramesWithTheirs(10, 42, 80);
    Check(mob.life == 80, "also when it comes in the middle of a frame, with the life that is left right behind it");
    mob.life -= 5;
    Frames(1);
    Check(Told("hit 42 -5;"), "one of ours is told");
    g_Server->Hit(7, 42, 10);
    FramesWithTheirs(10, 42, 80);                          // their game doesn't know of ours yet
    Check(mob.life == 65, "both at once count both");
    FramesWithTheirs(90, 42, 65);
    g_LinkIsHere = false;
    for (int k = 1; k <= 5; ++k) { g_Server->Hit(7, 42, 5); FramesWithTheirs(30, 42, 65 - 5 * k); }
    Check(botw::g_MayThink(botw::Address(mob)), "while Link isn't there nothing is held");
    g_LinkIsHere = true;
    FramesWithTheirs(20, 42, 40);
    g_Server->Hit(7, 42, 5);
    FramesWithTheirs(100, 42, 35);
    Check(mob.life == 35, "blows from while Link was away aren't counted twice");
    g_Told.clear();
    g_Server->Gone("MainField_Enemy_Bokoblin_Middle_42", 7);
    Frames(3);
    Check(!IsThere("Enemy_Bokoblin_Middle") && !Told("gone"), "killed by them, it dies here, and nobody is told again");
}

static void GreatOnes() {
    g_Told.clear();
    botw::FakeActor& talus = Add("Enemy_Golem_Junior", 43, 300, 20);
    Add("Enemy_SiteBoss_Bow", 44, 800, 20);
    Frames(5);
    Check(Told("mob 43 300;") && !Told("mob 44"), "a Stone Talus is told of, a boss of the story isn't");
    g_Server->Hit(7, 43, 50);
    FramesWithTheirs(30, 43, 250);
    Check(talus.life == 250 && talus.at.X() == 20 && talus.does == "Wait" && botw::g_MayThink(botw::Address(talus)),
          "it loses life with the others', but goes its own way");
    talus.life -= 20;
    Frames(1);
    Check(Told("hit 43 -20;"), "and they hear of blows from here");
    for (const char* n : {"Enemy_Golem_Junior", "Enemy_SiteBoss_Bow"})
        for (auto& a : botw::g_Actors) if (a.name == n) { a.number = 0; botw::End(botw::Address(a)); break; }
}

static void ToughOnes() {
    Check(tough::Life(13, 50, 1) == 19 && tough::Life(4000, 200, 15) == 124000 && tough::Life(13, 0, 5) == 13, "how much life for how many");
    g_Server->Tougher(50);
    botw::FakeActor& mob = Add("Enemy_Moriblin_Middle", 45, 100, 10);
    botw::FakeActor& far = Add("Enemy_Moriblin_Middle", 46, 100, -98);
    botw::FakeActor& hurt = Add("Enemy_Moriblin_Middle", 47, 60, 10);
    g_Told.clear();
    Frames(5);
    Check(mob.life == 150 && Told("mob 45 150;"), "with another player near an enemy has more life");
    Check(far.life == 100 && hurt.life == 60 && !Told("hit"), "not where only one is, and not one that is hurt already");
    FramesWithTheirs(30, 45, 200);
    Check(mob.life == 200, "it has what it has in its owner's game");
    Frames(60);
    g_Near = 0;
    Frames(5);
    const int alone = mob.life;
    g_Near = 2;
    Frames(5);
    Check(alone == 100 && mob.life == 200, "as long as nobody hits it, it goes with the players who are near");
    g_Near = 1;
    FramesWithTheirs(30, 45, 200);
    mob.life -= 30;
    Frames(1);
    FramesWithTheirs(90, 45, 170, true);
    Check(Told("hit 45 -30;") && mob.life == 170, "blows count as always");
    Frames(60);
    Check(mob.life == 170, "and then it stays as it is");
    g_Server->Hit(7, 46, 20);
    Frames(30);
    Check(far.life == 80, "a blow of the other's counts for one that was left alone, too");
    botw::FakeActor& late = Add("Enemy_Moriblin_Middle", 48, 100, 10);
    FramesWithTheirs(30, 48, 130, true);
    Check(late.life == 130, "whoever comes later sees what is left of one that is hurt, also if it is more than usual");
    FramesWithTheirs(30, 48, 100, true);
    Frames(90);
    Check(late.life == 100 && Told("mob 48 100;"), "and it gets nothing back when they have it, whatever the number");
    late.at = botw::Standing(150, 0, 0, 0);
    Frames(5);
    late.at = botw::Standing(10, 0, 0, 0);
    Frames(30);
    Check(late.life == 100, "nor when they have been away from it for a while");
    for (auto* a : {&mob, &far, &hurt, &late}) { a->number = 0; botw::End(botw::Address(*a)); }
    g_Server->Tougher(0);
}

static void JoinedTwice() {                                // while Link isn't there, with a long list each time
    Add("Barrel", 71, 1, 5);
    g_LinkIsHere = false;
    Frames(3);
    for (int again = 0; again < 2; ++again) {
        g_Server->Rules(29, true);
        for (int i = 0; i < 5000; ++i) g_Server->Gone(("MainField_Barrel_" + std::to_string(100000 + i)).c_str(), 0);
        g_Server->Gone("MainField_Barrel_71", 0);
    }
    g_LinkIsHere = true;
    Frames(1400);                                          // four of them in each
    bool there = false;
    for (auto& a : botw::g_Actors) there = there || (a.number == 71 && a.life);
    Check(!there, "joined twice while Link isn't there: all of the list still counts");
}

static void AfterAMoon() {
    g_Told.clear();
    g_Flags.insert("WM_BloodyDay");
    Add("Barrel", 70, 1, 5);
    g_Server->Gone("MainField_Barrel_70", 7);
    g_Server->Moon(false);
    Frames(10);
    Check(IsThere("Barrel"), "what was gone before a blood moon isn't any more");
    g_Server->Gone("MainField_Barrel_70", 7);
    Frames(10);
    Check(IsThere("Barrel"), "what goes after it waits for this game's own midnight");
    g_Flags.erase("WM_BloodyDay");
    Frames(3);
    botw::FakeActor* barrel = nullptr;
    for (auto& a : botw::g_Actors) if (a.number == 70) barrel = &a;
    Check(barrel && barrel->life == 0, "and is gone then");
    botw::End(botw::Address(*barrel));
}

static void Things() {
    g_Told.clear();
    Add("Barrel", 50, 1, 5);
    Frames(1);
    botw::End(botw::Address(botw::g_Actors.back()));
    Check(Times("gone MainField_Barrel_50;") == 1, "what Link breaks is told");
    Add("Weapon_Sword_001", 51, 10, 5);
    botw::FakeActor& pot = Add("Kibako_Contain_01", 52, 1, 30);
    pot.awake = false;
    g_Server->Gone("MainField_Weapon_Sword_001_51", 7);
    g_Server->Gone("MainField_Kibako_Contain_01_52", 7);
    Frames(3);
    Check(!IsThere("Weapon_Sword_001") && g_Flags.contains("MainField_Weapon_Sword_001_51"),
          "what they take is gone here, and stays so when the place is loaded anew");
    pot.awake = true;
    Frames(20);
    Check(pot.life == 0, "what was asleep breaks when it wakes up");
    botw::End(botw::Address(pot));
    // A player who joins hears of thousands. Those that are here go slowly, enemies with smoke.
    std::set<uintptr_t> barrels;
    for (uint32_t i = 0; i < 150; ++i) barrels.insert(botw::Address(Add("Barrel", 1000 + i, 1, 5)));
    for (uint32_t i = 0; i < 6000; ++i) g_Server->Gone(("MainField_Barrel_" + std::to_string(1000 + i)).c_str(), 0);
    Frames(200);
    for (const uintptr_t b : barrels) botw::End(b);
    Check(Times("gone ") == 1, "nothing of a long list is told back, even if it takes its time to go");
}

static void Dropped() {
    g_Told.clear();
    Add("Item_Fruit_A", 0, 0, 1);
    Frames(60);
    Check(Times("drop 1 Item_Fruit_A 1 0;") == 1, "what Link lays down is told once it lies still");
    g_Server->Dropped(5, g_Client.Number(), 1, {{"MainField", 1, 0, 0, 0, 0}, "Item_Fruit_A", 0, 0, 0});
    Frames(200);
    Check(Times("drop") == 1, "and not again once the server has answered");
    g_Server->Taken(5, 7);
    Frames(3);
    Check(!IsThere("Item_Fruit_A"), "taken by the other, it is gone here");
    g_Server->Dropped(6, 7, 1, {{"MainField", 10, 0, 0, 0, 0}, "Weapon_Sword_002", 700, 1, 9});
    Frames(5);
    Check(IsThere("Weapon_Sword_002") && botw::g_Actors.back().life == 700 && botw::g_Actors.back().bonus.much == 9,
          "a sword of theirs lies here as it is there");
    botw::End(botw::Address(botw::g_Actors.back()));
    Frames(3);
    Check(Times("taken 6;") == 1, "Link takes it, and the others are told");
    Add("Item_Meat_01", 0, 0, 40);
    Frames(60);
    Check(!Told("Item_Meat_01"), "what the game itself puts somewhere is nobody's");
    botw::FakeActor& crate = Add("Kibako_Contain_01", 53, 1, 60);
    Check(botw::g_MayDrop(botw::Address(crate)), "what Link breaks leaves its things behind");
    Add("Item_Meat_02", 0, 0, 62);
    Frames(60);
    Check(Told("Item_Meat_02 62"), "and those are told, also far from him");
    g_Server->Dropped(8, 7, 3, {{"MainField", 10, 0, 0, 0, 0}, "Item_Fruit_B", 0, 0, 0});
    Frames(3);
    g_Followed = 7;
    g_Server->Rules(29, true);
    Frames(1);
    Check(g_Followed == 7 && IsThere("Item_Fruit_B"), "back on the same server, all is as it was");
    g_Server->Rules(29, false);
    Frames(1);
    Check(!g_Followed && !IsThere("Item_Fruit_B"), "on one that has started anew the numbers mean others");
}

static void Chests() {
    const char* chest = "MainField_TBox_Field_Stone_246237684";
    g_Told.clear();
    Check(g_MayOpen(chest) == botw::May::Wait && g_MayOpen(chest) == botw::May::Wait && Times("claim") == 1, "before a chest opens the server is asked, once");
    g_Server->Claimed(chest, false);
    Check(g_MayOpen(chest) == botw::May::No, "it can say no");
    g_MayOpen(chest);
    g_Now += base::kTicksPerSecond;
    const bool waits = g_MayOpen(chest) == botw::May::Wait;
    g_Now += base::kTicksPerSecond;
    Check(waits && g_MayOpen(chest) == botw::May::Yes, "without an answer it opens after a while");
    g_Now += 20 * base::kTicksPerSecond;
    g_Online = false;
    Check(g_MayOpen(chest) == botw::May::Yes, "and at once without a server");
    g_Online = true;
}

static void Ways() {                                       // mod/way.hpp
    const auto far = [](float metres) { ui::Str<32> s; way::Far(s, metres); return std::string(s.s); };
    const auto where = [](float x, float z) { return std::string(way::Where(x, z)); };
    Check(far(0.4f) == "0 m" && far(999.9f) == "999 m" && far(1000) == "1.0 km" && far(12345) == "12.3 km", "distances in words");
    Check(where(0, -5) == "north" && where(5, 0) == "east" && where(0, 5) == "south" && where(-5, 0) == "west" && where(5, -5) == "north-east" &&
              where(-5, 4) == "south-west" && where(1, 9) == "south", "directions in words");
    Check(way::Metres({"A", 3, 0, 4, 0, 0}, {"B", 0, 0, 0, 0, 0}) == 5 && !way::Place("")[0] && ui::Eq(way::Place("MainField"), "outside") &&
              ui::Eq(way::Place("CDungeon/Dungeon012"), "in a shrine"), "how far, and in what kind of place");
}

int main() {
    g_Link.life = 20;
    g_Link.at = botw::Standing(0, 0, 0, 0);
    shared_world::Start(g_Client);
    g_Server = g_Client.setup.world;
    g_Server->Rules(29, false);
    Frames(40);
    Enemies();
    GreatOnes();
    ToughOnes();
    Things();
    AfterAMoon();
    Dropped();
    Chests();
    Ways();
    JoinedTwice();
    return g_Fails != 0;
}
