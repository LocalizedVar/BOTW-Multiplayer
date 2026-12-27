#include "enemies.hpp"
#include "actors.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "players.hpp"
#include "shared_world.hpp"
#include "tough.hpp"

namespace enemies {
namespace {

using namespace actors;
constexpr uint64_t kSecond = base::kTicksPerSecond;
constexpr unsigned kMost = 96;                             // of them near a player, or that were near and are still there
constexpr float kReach = 100;                              // metres: further away they sleep
constexpr uint64_t kTellEvery = kSecond / 10;
// Others tell of theirs ten times a second. After six times without a word it moves by itself again; that another player's game may have it takes the
// server 1.5 seconds (kMobMs).
constexpr uint64_t kSilent = kSecond * 6 / 10;
// Whoever hits one has it, for 6 seconds on the server (kHitMs). What still comes from the one before is
// from before the hit, and is left out for this long.
constexpr uint64_t kOursAfterHit = kSecond * 7 / 10;
constexpr uint64_t kOwnLife = 2 * kSecond;                 // likewise for its life: ours is lower, the others don't know yet

mp::Client* g_Client = nullptr;

// What another player's game says of one.
struct Told {
    uint32_t number;                                       // 0: free
    uint32_t whose;                                        // the other player's
    mp::Mob last;
    uint64_t heard, before;                                // when `last` came, and the one before it
    bool news;
} g_Told[kMost];
std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;                // for these

struct Enemy {
    uint32_t number;                                       // 0: free
    int life;                                              // at the last look
    int whole;                                             // the life it has in the game
    bool hurt;                                             // from then on its life only goes down
    int owed;                                              // what this player has taken from it and nobody has been told yet
    bool there, follows;
    uint64_t hit, sent;                                    // when: by this player; told to the server
    // Where it was when the last word came, and how long it takes to where it is now
    Spot from;
    float fromTurn, ticks;
    uint64_t since;
    char does[mp::kMaxThing];
} g_Enemies[kMost];
std::atomic<uint32_t> g_Still[kMost];                      // those that follow: they don't think for themselves

bool MayThink(uintptr_t actor) {                           // on several of the game's threads
    const uint32_t number = botw::MapNumberOf(actor);
    if (number) for (const auto& s : g_Still) if (s.load(std::memory_order_relaxed) == number) return false;
    return true;
}

enum Shares { kNothing, kLife, kAll };                      // kLife: each game moves its own
Shares What(const char* name) {
    static constexpr const char* kKinds[] = {"Bokoblin", "Moriblin", "Lizalfos", "Wizzrobe", "Chuchu", "Keese",
                                             "Octarock", "Lynel", "Giant", "Guardian", "Assassin_Junior", "Assassin_Middle"};
    if (!ui::StartsWith(name, "Enemy_")) return kNothing;
    for (const char* k : kKinds) if (ui::StartsWith(name + 6, k)) return kAll;
    return ui::StartsWith(name + 6, "Golem") || ui::StartsWith(name + 6, "Sandworm") ? kLife : kNothing;
}

Enemy* Find(uint32_t number, const char* name, int life) { // or a new one; null: too many
    Enemy* unused = nullptr;
    for (Enemy& e : g_Enemies) {
        if (e.number == number) return &e;
        if (!e.number) unused = &e;
    }
    if (!unused) return nullptr;
    *unused = {};
    unused->number = number;
    unused->life = life;
    unused->whole = botw::ItemValue(name, "generalLife");
    unused->hurt = life != unused->whole;
    return unused;
}

Told Ask(uint32_t number, uint64_t upTo) {                 // what came after `upTo` is no news yet
    mp::Lock l(g_Busy);
    for (Told& t : g_Told) if (t.number == number) {
        Told out = t;
        out.news = t.news && t.heard <= upTo;
        t.news = t.news && !out.news;
        return out;
    }
    return {};
}

void Follow(Enemy& e, uintptr_t actor, const Told& t, uint64_t now) {
    constexpr float kJump = 15;                            // metres: further than any runs between two words
    const Spot to{t.last.x, t.last.y, t.last.z};
    if (!e.follows || t.news) {
        e.from = Of(actor);
        e.fromTurn = botw::TurnOf(botw::PlaceOf(actor));
        if (to.Far(e.from) > kJump * kJump) e.from = to;
        const float least = static_cast<float>(kTellEvery), took = static_cast<float>(t.heard - t.before);
        e.ticks = (took > least && took < 3 * least ? took : least) * kLonger;
        e.since = now;
        if (t.last.does[0] && !ui::Eq(t.last.does, e.does)) botw::Animate(actor, t.last.does);
        mp::Copy(e.does, t.last.does);
    }
    const float past = static_cast<float>(now - e.since) / e.ticks, k = past < 1 ? past : 1;
    botw::PutActor(actor, botw::Standing(e.from.x + (to.x - e.from.x) * k, e.from.y + (to.y - e.from.y) * k, e.from.z + (to.z - e.from.z) * k,
        Around(e.fromTurn + Around(t.last.turn - e.fromTurn) * k)));
}

void SetLife(Enemy& e, uintptr_t actor, int to) {          // only downwards, and not to 0: that it is dead is told by itself
    int* life = botw::LifeOf(actor);
    if (!life) return;
    if (to < *life && *life > 0) *life = to > 0 ? to : 1;
    e.life = *life;
}

// As long as nobody has hit it, it has as much life as fits the number of players who are near it now.
void Grow(Enemy& e, uintptr_t actor, const players::Seen* seen, unsigned others) {
    if (e.hurt || !g_Tougher) return;
    const Spot at = Of(actor);
    unsigned near = 0;
    for (unsigned i = 0; i < others; ++i) near += at.Far(seen[i].x, seen[i].y, seen[i].z) < kReach * kReach;
    const int want = tough::Life(e.whole, g_Tougher, near);
    if (want != e.life) *botw::LifeOf(actor) = e.life = want;
}
void TakeLife(Enemy& e, uintptr_t actor, const mp::Mob& there) {       // as it is in its owner's game
    if (e.hurt || !there.life) return SetLife(e, actor, there.life);
    *botw::LifeOf(actor) = e.life = there.life;            // here nobody has hit it: what they say is right, more or less
    e.hurt = there.hurt != 0;
}

void Describe(mp::Mob& m, uintptr_t actor, const Enemy& e, bool ask) {
    const botw::Matrix& at = botw::PlaceOf(actor);
    m.number = e.number;
    m.x = at.X(); m.y = at.Y(); m.z = at.Z();
    m.turn = botw::TurnOf(at);
    m.life = static_cast<uint16_t>(e.life > 65535 ? 65535 : e.life);
    m.mine = ask;
    m.hurt = e.hurt;
    mp::Copy(m.does, botw::AnimationOf(actor));
}

// One enemy, for one frame. `moves`: it goes where it goes in its owner's game. True if the server is to hear of it: it is ours, or should become ours (`ask`).
bool Look(uintptr_t actor, uint32_t number, bool moves, const Spot& link, const players::Seen* seen, unsigned others, uint64_t now, uint64_t upTo,
          Enemy*& e, bool& ask) {
    const int* life = botw::LifeOf(actor);
    const float far = Of(actor).Far(link);
    if (!life || *life <= 0) return false;
    if (far > kReach * kReach) {                           // it sleeps, but whether it is hurt has to be known when it is near again
        for (Enemy& k : g_Enemies) if (k.number == number) { k.there = true; k.follows = false; k.life = *life; g_Still[&k - g_Enemies] = 0; }
        return false;
    }
    e = Find(number, botw::NameOf(actor), *life);
    if (!e) return false;
    e->there = true;
    if (*life < e->life) {                                 // nobody but this player's game can have done that
        e->owed += e->life - *life;
        e->hit = now;
        e->hurt = true;
    } else if (*life > e->life) e->owed = 0;
    e->life = *life;
    // With nobody near or no connection it waits until there is someone to tell.
    if (others && e->owed && g_Client->Hit(number, static_cast<uint16_t>(e->owed > 65535 ? 65535 : e->owed))) e->owed = 0;

    const Told told = others ? Ask(number, upTo) : Told{};
    const bool ours = e->hit && now - e->hit < kOursAfterHit, follows = told.number && now - told.heard < kSilent && !ours;
    ask = ours;
    if (follows) {
        if (told.news && (!e->hit || now - e->hit > kOwnLife)) TakeLife(*e, actor, told.last);
        if (moves) Follow(*e, actor, told, now);
        const Spot at = Of(actor);
        // Clearly nearer to this player: two thirds of the other's way and 3 metres less. Or it would go to and fro between two who stand side by side.
        for (unsigned i = 0; i < others; ++i) if (seen[i].number == told.whose) ask = far * 2.25f + 9 < at.Far(seen[i].x, seen[i].y, seen[i].z);
    } else {
        Grow(*e, actor, seen, others);
        if (e->follows) e->does[0] = 0;
    }
    e->follows = follows;
    g_Still[e - g_Enemies] = follows && moves ? number : 0;
    return others && (!follows || ask) && now - e->sent >= kTellEvery;
}

void LogAll(uint64_t now) {                                // for tests
#if MOD_DEV
    static uint64_t s_Said = 0;
    if (now - s_Said < 2 * kSecond) return;
    s_Said = now;
    botw::EachActor([](uintptr_t a) {
        const uint32_t number = botw::MapNumberOf(a);
        const Spot at = Of(a);
        for (const Enemy& e : g_Enemies) if (number && e.number == number)
            base::Log("enemy %u %s %.1f %.1f %.1f life %d %s", number, e.follows ? "follows" : "ours", at.x, at.y, at.z, e.life, botw::AnimationOf(a));
    });
#else
    (void)now;
#endif
}

}  // namespace

void Heard(uint32_t whose, const mp::Mob* mobs, unsigned count) {
    const uint64_t now = base::Ticks();
    mp::Lock l(g_Busy);
    for (unsigned i = 0; i < count; ++i) {
        Told *to = nullptr, *oldest = &g_Told[0];
        for (Told& t : g_Told) {
            if (t.number == mobs[i].number) to = &t;
            if (t.heard < oldest->heard) oldest = &t;
        }
        if (!to) { to = oldest; *to = {}; }
        *to = {mobs[i].number, whose, mobs[i], now, to->heard, true};
    }
}

void Hit(uint32_t number, uint32_t lost) {
    for (Enemy& e : g_Enemies) if (number && e.number == number) {
        e.hurt = true;
        botw::EachActor([&](uintptr_t a) { if (botw::MapNumberOf(a) == number) SetLife(e, a, e.life - static_cast<int>(lost < 65536 ? lost : 65535)); });
    }
}

void Frame(const botw::Matrix& link, uint64_t upTo) {
    static mp::Mob s_Tell[mp::kMaxMobs];
    players::Seen seen[players::kMostSeen];
    const bool shared = shared_world::Shared();
    const unsigned others = shared ? players::Near(seen) : 0;
    const uint64_t now = base::Ticks();
    unsigned tell = 0;
    for (Enemy& e : g_Enemies) e.there = false;
    if (shared) botw::EachActor([&](uintptr_t a) {
        const uint32_t number = botw::MapNumberOf(a);
        Shares what;
        if (!number || (what = What(botw::NameOf(a))) == kNothing || shared_world::IsGone(number)) return;
        Enemy* e = nullptr;
        bool ask = false;
        if (!Look(a, number, what == kAll, Of(link), seen, others, now, upTo, e, ask) || tell == mp::kMaxMobs) return;
        e->sent = now;
        Describe(s_Tell[tell++], a, *e, ask);
    });
    for (Enemy& e : g_Enemies) if (e.number && !e.there) { g_Still[&e - g_Enemies] = 0; e.number = 0; }
    LogAll(now);
    g_Client->Mobs(s_Tell, tell);
}

void Forget() { for (auto& s : g_Still) s = 0; }

void Start(mp::Client& client) {
    g_Client = &client;
    botw::AskBeforeThinking(MayThink);
}

}  // namespace enemies
