#include "shared_world.hpp"
#include "actors.hpp"
#include "addons.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "botw/chests.hpp"
#include "botw/flags.hpp"
#include "discoveries.hpp"
#include "enemies.hpp"
#include "fights.hpp"
#include "help.hpp"
#include "loose.hpp"
#include "players.hpp"
#include "together.hpp"

namespace shared_world {
namespace {

constexpr uint64_t kSecond = base::kTicksPerSecond;
using GoneThing = char[mp::kMaxChest];

mp::Client* g_Client = nullptr;
std::atomic<uint16_t> g_Rules{0};                           // as they were told last

// ---- from the client's thread to the game's ---------------------------------

constexpr unsigned kMostGone = 8192;                       // a new player hears of up to 8000 at once
std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;                // for these, and for g_Claim
GoneThing g_Gone[kMostGone];
unsigned g_GoneIn = 0, g_GoneOut = 0;
News g_News;
bool g_MoonIsOver = false;                                 // the server says so: the game may take a moment longer

struct Events final : mp::WorldEvents {
    void Rules(uint16_t rules, bool sameWorld) override {
        g_Rules = rules;
        mp::Lock l(g_Busy);
        g_News.Anew(sameWorld);
        g_GoneOut = g_GoneIn;                              // all of it is told again now, and there is no room for it twice
        together::Joined();
        addons::Joined();
        if (!sameWorld) players::Follow(0);                // the numbers of the players begin anew, too
    }
    void Tougher(uint16_t percent) override { enemies::g_Tougher = percent; }
    void RulesNow(uint16_t rules) override { g_Rules = rules; }
    void Time(float hour, bool passed) override { together::Time(hour, passed); }
    void Weather(uint8_t climate, uint8_t weather) override { together::Weather(climate, weather); }
    void Moon(bool tonight) override {
        together::Moon(tonight);
        if (tonight) return;
        mp::Lock l(g_Busy);                                // what was gone before is back now
        g_GoneOut = g_GoneIn;
        g_MoonIsOver = true;
    }
    void Warp(const mp::Place& to) override { together::Warp(to); }
    void HelpedUp(uint32_t who) override { help::HelpedUp(who); }
    void Board(const char* title, const mp::BoardLine* lines, unsigned count) override { addons::Board(title, lines, count); }
    void Countdown(const char* text, uint16_t seconds) override { addons::Countdown(text, seconds); }
    void Give(const char* item) override { addons::Give(item); }
    void Found(uint8_t what, const char* who) override { discoveries::Heard(what, who); }
    void Gone(const char* thing, uint32_t) override {
        mp::Lock l(g_Busy);
        if (g_GoneIn - g_GoneOut < kMostGone) mp::Copy(g_Gone[g_GoneIn++ % kMostGone], thing);
        else base::Log("too much is gone at once, %s stays here", thing);
    }
    void Mobs(uint32_t whose, const mp::Mob* mobs, unsigned count) override { enemies::Heard(whose, mobs, count); }
    void Hit(uint32_t, uint32_t mob, uint16_t lost) override { mp::Lock l(g_Busy); g_News.Hit(mob, lost); }
    void Struck(uint32_t who, uint16_t quarters, bool down) override { fights::Struck(who, quarters, down); }
    void Dropped(uint32_t number, uint32_t who, uint32_t theirs, const mp::Thing& thing) override {
        mp::Lock l(g_Busy);
        if (!g_News.Dropped(number, who, theirs, thing)) base::Log("no room for the news of %s", thing.name);
    }
    void Taken(uint32_t number, uint32_t) override {
        mp::Lock l(g_Busy);
        if (!g_News.Taken(number)) base::Log("no room for the news that %u is taken", number);
    }
    void Claimed(const char* chest, bool ours) override;
} g_Events;

// ---- chests: who touches one first ------------------------------------------

struct { char chest[mp::kMaxChest]; uint64_t asked; botw::May may; } g_Claim;      // Link opens one at a time
void Events::Claimed(const char* chest, bool ours) {
    mp::Lock l(g_Busy);
    if (ui::Eq(g_Claim.chest, chest)) g_Claim.may = ours ? botw::May::Yes : botw::May::No;
}

botw::May MayOpen(const char* chest) {                     // every frame, on one of the game's threads
    constexpr uint64_t kOld = 10 * kSecond;                // he had turned away meanwhile: ask again
    constexpr uint64_t kNoAnswer = kSecond * 3 / 2;        // rather opened twice than never
    const uint64_t now = base::Ticks();
    {
        mp::Lock l(g_Busy);
        if (ui::Eq(g_Claim.chest, chest) && now - g_Claim.asked < kOld) {
            const botw::May may = g_Claim.may;
            if (may == botw::May::Wait) return now - g_Claim.asked > kNoAnswer ? botw::May::Yes : may;
            g_Claim.chest[0] = 0;
            base::Log("chest %s is %s", chest, may == botw::May::Yes ? "ours" : "someone else's");
            return may;
        }
        mp::Copy(g_Claim.chest, chest);
        g_Claim.asked = now;
        g_Claim.may = botw::May::Wait;
    }
    if (g_Client->Claim(chest)) return botw::May::Wait;
    mp::Lock l(g_Busy);                                    // not connected
    g_Claim.chest[0] = 0;
    return botw::May::Yes;
}

// ---- what is gone -----------------------------------------------------------

class Recent {                                             // numbers of things on the map, for half a minute: a dying enemy takes a few seconds to go
public:
    void Mark(uint32_t number) {
        auto& e = m_All[m_Next++ % kMost];
        e.number = 0;                                      // others may be reading it
        e.at = base::Ticks();
        e.number = number;
    }
    bool Has(uint32_t number) const {
        for (const auto& e : m_All) if (number && e.number == number && base::Ticks() - e.at < 30 * kSecond) return true;
        return false;
    }

private:
    static constexpr unsigned kMost = 256;                 // at most 4 a frame are removed when a player joins, and only of those that are here
    struct { std::atomic<uint32_t> number{0}; std::atomic<uint64_t> at{0}; } m_All[kMost];
    std::atomic<unsigned> m_Next{0};
};
Recent g_Told;                                             // everyone knows that it is gone: here it is about to be
Recent g_Quiet;                                            // we remove it for others, so it leaves nothing behind

void OnGone(uintptr_t actor) {                             // on several of the game's threads, and sometimes twice for the same
    const uint32_t number = botw::MapNumberOf(actor);
    if (!number) return loose::Ended(actor);
    if (!Shared() || g_Told.Has(number)) return;
    ui::Str<mp::kMaxChest + 1> thing;
    thing.Add(botw::MapType()).Ch('_').Add(botw::NameOf(actor)).Ch('_').Num(number);
    if (!mp::GoodThing(thing.s)) return;
    g_Told.Mark(number);
    base::Log("gone: %s%s", thing.s, g_Client->Gone(thing.s) ? "" : ", but too much waits for the server: nobody will hear of it");
}

bool MayDrop(uintptr_t actor) {                            // likewise
    if (g_Quiet.Has(botw::MapNumberOf(actor))) return false;
    loose::Spilled(actor);
    return true;
}

// Gone for the others while it wasn't awake here: it may be about to be loaded, or asleep. What is loaded later isn't made at all, because of its flag.
// So only the last ones matter, and not for longer than Link may stay near something that sleeps.
struct { uint32_t number; uint64_t since; } g_Awaited[256];
unsigned g_NextAwaited = 0;

void KillQuietly(uintptr_t enemy) {
    // What it holds falls down for whoever has killed it: they tell of that.
    uintptr_t held[8];
    unsigned n = 0;
    botw::EachActor([&](uintptr_t a) { if (n < 8 && !botw::MapNumberOf(a) && actors::IsWeapon(a) && botw::HolderOf(a) == enemy) held[n++] = a; });
    while (n) botw::RemoveActor(held[--n]);
    botw::KillActor(enemy);
}

void RemoveForOthers(uintptr_t actor) {
    static constexpr const char* kTaken[] = {"Item_", "Weapon_", "PutRupee", "Animal_"};
    const char* name = botw::NameOf(actor);
    base::Log("removed for others: %s %u", name, botw::MapNumberOf(actor));
    g_Told.Mark(botw::MapNumberOf(actor));
    g_Quiet.Mark(botw::MapNumberOf(actor));
    if (ui::StartsWith(name, "Enemy_")) return KillQuietly(actor);
    bool taken = mp::names::Arrow(name);
    for (const char* k : kTaken) taken = taken || ui::StartsWith(name, k);
    int* life = taken ? nullptr : botw::LifeOf(actor);
    if (life) *life = 0;                                   // it breaks
    else botw::RemoveActor(actor);
}

void Remove(const char* thing) {
    const uint32_t number = mp::NumberAtEnd(thing);
    uintptr_t actor = 0;
    botw::SetFlag(thing, true);                            // so that it doesn't come back when this part of the world is loaded again
    botw::EachActor([&](uintptr_t a) { if (botw::MapNumberOf(a) == number) actor = a; });
    if (actor) RemoveForOthers(actor);
    else g_Awaited[g_NextAwaited++ % 256] = {number, base::Ticks()};
}

void LookForAwaited() {
    const uint64_t now = base::Ticks();
    uintptr_t found[16];
    unsigned n = 0, waiting = 0;
    for (auto& w : g_Awaited) {
        if (now - w.since > 600 * kSecond) w.number = 0;
        waiting += w.number != 0;
    }
    if (!waiting) return;
    botw::EachActor([&](uintptr_t a) {
        const uint32_t number = botw::MapNumberOf(a);
        if (number) for (auto& w : g_Awaited) if (w.number == number && n < 16) { found[n++] = a; w.number = 0; }
    });
    while (n) RemoveForOthers(found[--n]);
}

// ---- every frame ------------------------------------------------------------

// After a blood moon what others take is gone anew. That has to wait until this player's game has brought everything back.
bool StillMoon(uint64_t now) {
    static uint64_t s_Until = 0;
    bool over;
    { mp::Lock l(g_Busy); over = g_MoonIsOver; g_MoonIsOver = false; }
    if (over) {
        s_Until = now + 120 * kSecond;
        for (auto& w : g_Awaited) w.number = 0;
    }
    if (now < s_Until && !botw::GetFlag(together::kMoonTonight)) s_Until = 0;
    return now < s_Until;
}

bool NextNews(NewsItem& out) { mp::Lock l(g_Busy); return g_News.Next(out); }
bool NextGone(GoneThing& out) {
    mp::Lock l(g_Busy);
    if (g_GoneOut == g_GoneIn) return false;
    mp::Copy(out, g_Gone[g_GoneOut++ % kMostGone]);
    return true;
}

void OnFrame() {
    static NewsItem s_Item;
    static unsigned s_Frame = 0;
    static uint64_t s_Since = 0;                           // Link is here
    botw::Matrix link;
    const uint64_t now = base::Ticks();                    // what comes from here on waits for the next frame: a blow and what it has left belong together
    const bool here = botw::Link(link);
    if (!here || !s_Since) s_Since = here ? now : 0;
    const bool settled = here && now - s_Since > kSecond;  // the game does so first
    if (!settled) { mp::Lock l(g_Busy); g_News.ForgetHits(); }             // meanwhile the others tell what life is left: it would be lost twice
    if (!here) return enemies::Forget();
    if (settled) {
        for (int i = 0; i < 64 && NextNews(s_Item); ++i) {
            if (s_Item.kind == NewsItem::kHit) enemies::Hit(s_Item.number, s_Item.lost);
            else loose::Take(s_Item);
        }
        const bool moon = StillMoon(now);
        if (++s_Frame % 8 == 0) LookForAwaited();
        GoneThing thing;
        for (int i = 0; i < 4 && !moon && NextGone(thing); ++i) Remove(thing);             // few at a time: each looks at all actors
    }
    enemies::Frame(link, now);
    loose::Frame(link);
}

}  // namespace

uint16_t Rules() { return g_Client && g_Client->Now() == mp::State::Online ? g_Rules.load() : uint16_t{0}; }
bool Shared() { return (g_Rules & mp::kSharedWorld) != 0; }
bool IsGone(uint32_t number) { return g_Told.Has(number); }

void Start(mp::Client& client) {
    g_Client = &client;
    client.setup.world = &g_Events;
    enemies::Start(client);
    loose::Start(client);
    botw::OnGone(OnGone);
    botw::AskBeforeDrops(MayDrop);
    botw::AskBeforeChests(MayOpen);
    botw::OnFrame(OnFrame);
}

}  // namespace shared_world
