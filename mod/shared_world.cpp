#include "shared_world.hpp"
#include <atomic>
#include "actors.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "base/thread.hpp"
#include "botw/chests.hpp"
#include "botw/items.hpp"
#include "botw/link_twin.hpp"
#include "botw/puppet.hpp"
#include "botw/world.hpp"
#include "fights.hpp"
#include "players.hpp"
#include "ui/text_util.hpp"

namespace shared_world {
namespace {

using namespace actors;
constexpr uint64_t kSecond = base::kTicksPerSecond;

mp::Client* g_Client = nullptr;
std::atomic<uint8_t> g_Rules{0};
bool Shared() { return (g_Rules & mp::kSharedWorld) && g_Client->Now() == mp::State::Online; }
template <size_t N> void Copy(char (&to)[N], const char* from) { size_t i = 0; for (; from[i] && i + 1 < N; ++i) to[i] = from[i]; for (; i < N; ++i) to[i] = 0; }

// ---- from the client's thread to the game's ---------------------------------

std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;                // for these
struct { char name[mp::kMaxChest]; } g_Gone[8192];         // a new player hears of up to 8000 at once
unsigned g_GoneIn = 0, g_GoneOut = 0;
struct News { enum Kind : uint8_t { kRules, kHit, kDropped, kTaken } kind; uint32_t a, b, c; mp::Thing thing; } g_News[512];
unsigned g_NewsIn = 0, g_NewsOut = 0;

// An enemy that another player's game moves, or that ours does.
struct Moved {
    uint32_t number;                                       // 0: free
    uint32_t whose;                                        // the other player's
    mp::Mob last;
    uint64_t heard, before;                                // when `last` came, and the one before it
    bool news;
} g_Heard[64];

struct Tell final : mp::WorldEvents {
    void Put(const News& n) {
        for (int i = 0; i < 2000; ++i, base::Sleep(1)) {   // full only while the game loads
            mp::Lock l(g_Busy);
            if (g_NewsIn - g_NewsOut == 512) continue;
            g_News[g_NewsIn++ % 512] = n;
            return;
        }
    }
    void Rules(uint8_t rules) override { g_Rules = rules; Put({News::kRules, 0, 0, 0, {}}); }
    void Gone(const char* thing, uint32_t) override {
        mp::Lock l(g_Busy);
        if (g_GoneIn - g_GoneOut < 8192) Copy(g_Gone[g_GoneIn++ % 8192].name, thing);
    }
    void Mobs(uint32_t whose, const mp::Mob* mobs, unsigned count) override {
        const uint64_t now = base::Ticks();
        mp::Lock l(g_Busy);
        for (unsigned i = 0; i < count; ++i) {
            Moved *m = nullptr, *old = &g_Heard[0];
            for (Moved& h : g_Heard) { if (h.number == mobs[i].number) m = &h; if (h.heard < old->heard) old = &h; }
            if (!m) { m = old; *m = {}; }
            m->number = mobs[i].number; m->whose = whose; m->last = mobs[i]; m->before = m->heard; m->heard = now; m->news = true;
        }
    }
    void Hit(uint32_t, uint32_t mob, uint16_t lost) override { Put({News::kHit, mob, lost, 0, {}}); }
    void Struck(uint32_t who, uint16_t quarters, bool down) override { fights::Struck(who, quarters, down); }
    void Dropped(uint32_t number, uint32_t who, uint32_t theirs, const mp::Thing& thing) override { Put({News::kDropped, number, who, theirs, thing}); }
    void Taken(uint32_t number, uint32_t who) override { Put({News::kTaken, number, who, 0, {}}); }
    void Claimed(const char* chest, bool ours) override;
} g_Tell;

// ---- chests: who touches one first ------------------------------------------

struct { char chest[mp::kMaxChest]; uint64_t asked; botw::May may; } g_Claim;      // Link opens one at a time
void Tell::Claimed(const char* chest, bool ours) {
    mp::Lock l(g_Busy);
    if (ui::Eq(g_Claim.chest, chest)) g_Claim.may = ours ? botw::May::Yes : botw::May::No;
}
botw::May MayOpen(const char* chest) {                     // on one of the game's threads
    const uint64_t now = base::Ticks();
    {
        mp::Lock l(g_Busy);
        if (ui::Eq(g_Claim.chest, chest) && now - g_Claim.asked < 10 * kSecond) {
            if (g_Claim.may == botw::May::Wait) return now - g_Claim.asked > kSecond * 3 / 2 ? botw::May::Yes : botw::May::Wait;       // no answer: rather twice than never
            const botw::May may = g_Claim.may;
            g_Claim.chest[0] = 0;
            base::Log("chest %s is %s", chest, may == botw::May::Yes ? "ours" : "someone else's");
            return may;
        }
        Copy(g_Claim.chest, chest);
        g_Claim.asked = now;
        g_Claim.may = botw::May::Wait;
    }
    if (g_Client->Claim(chest)) return botw::May::Wait;
    mp::Lock l(g_Busy);                                    // not connected
    g_Claim.chest[0] = 0;
    return botw::May::Yes;
}

// ---- what is gone -----------------------------------------------------------

class Recent {                                             // numbers of things on the map, for half a minute
public:
    void Mark(uint32_t number) { auto& e = m_All[m_Next++ % 64]; e.number = 0; e.at = base::Ticks(); e.number = number; }
    bool Has(uint32_t number) const {
        for (const auto& e : m_All) if (number && e.number == number && base::Ticks() - e.at < 30 * kSecond) return true;
        return false;
    }
private:
    struct { std::atomic<uint32_t> number{0}; std::atomic<uint64_t> at{0}; } m_All[64];
    std::atomic<unsigned> m_Next{0};
};
Recent g_Told, g_Quiet;                                    // everyone knows; we remove it for others, so it leaves nothing behind

std::atomic<uintptr_t> g_Ended[32];                        // actors that aren't from the map: picked up, burnt, broken
std::atomic<unsigned> g_NextEnded{0};

void OnEnd(uintptr_t actor) {                              // on several of the game's threads
    const uint32_t number = Number(actor);
    if (!number) { if (mp::GoodLoose(Name(actor))) g_Ended[g_NextEnded++ % 32] = actor; return; }
    if (!Shared() || g_Told.Has(number)) return;           // more than one of these functions runs for the same
    ui::Str<mp::kMaxChest + 1> thing;
    thing.Add(botw::MapType()).Ch('_').Add(Name(actor)).Ch('_').Num(number);
    if (!mp::GoodThing(thing.s)) return;
    g_Told.Mark(number);
    g_Client->Gone(thing.s);
    base::Log("gone: %s", thing.s);
}
base::Hook<void(uintptr_t)> TakenHook;                     // there is another such function, for those that are only too far away now
void OnTaken(uintptr_t actor) { OnEnd(actor); TakenHook.original(actor); }
base::Hook<void(uintptr_t, int)> KilledHook;
void OnKilled(uintptr_t actor, int type) { OnEnd(actor); KilledHook.original(actor, type); }

struct Spill { float x, y, z; std::atomic<uint64_t> at; } g_Spills[8];     // where something has just left things behind here
std::atomic<unsigned> g_NextSpill{0};
base::Hook<void(uintptr_t, uintptr_t, bool)> DropsHook;
void OnDrops(uintptr_t manager, uintptr_t actor, bool what) {
    if (g_Quiet.Has(Number(actor))) return;
    Spill& s = g_Spills[g_NextSpill++ % 8];
    s.x = X(actor); s.y = Y(actor); s.z = Z(actor); s.at = base::Ticks();
    DropsHook.original(manager, actor, what);
}

uintptr_t HolderOf(uintptr_t weapon) { return Virtual<uintptr_t>(weapon, game::Weapon_getHolder); }
bool IsWeapon(uintptr_t a) {                               // not sheaths and quivers: they have other functions
    static constexpr const char* kKinds[] = {"Sword_", "Lsword_", "Spear_", "Bow_", "Shield_"};
    const char* name = Name(a);
    if (ui::StartsWith(name, "Weapon_")) for (const char* k : kKinds) if (ui::StartsWith(name + 7, k)) return true;
    return false;
}
void Delete(uintptr_t actor) { base::Call<void(uintptr_t, int)>(game::Actor_deleteWithoutDrops)(actor, 1); }

// Gone for the others while it wasn't awake here: it may be about to be loaded, or asleep.
struct { uint32_t number; uint64_t since; } g_Awaited[256];
unsigned g_NextAwaited = 0;

void RemoveActor(uintptr_t actor) {
    const char* name = Name(actor);
    base::Log("removed for others: %s %u", name, Number(actor));
    g_Told.Mark(Number(actor));
    g_Quiet.Mark(Number(actor));
    if (ui::StartsWith(name, "Enemy_")) {
        // What it holds falls down for whoever has killed it: they tell of that.
        uintptr_t held[8];
        unsigned n = 0;
        Each([&](uintptr_t a) { if (n < 8 && !Number(a) && IsWeapon(a) && HolderOf(a) == actor) held[n++] = a; });
        while (n) Delete(held[--n]);
        Virtual<void>(actor, game::Actor_kill, 3);         // dies at once, with its smoke
        return;
    }
    static constexpr const char* kTaken[] = {"Item_", "Weapon_", "PutRupee", "Animal_", "Obj_Arrow", "Obj_BombArrow", "Obj_FireArrow", "Obj_IceArrow", "Obj_ElectricArrow"};
    for (const char* k : kTaken) if (ui::StartsWith(name, k)) { Delete(actor); return; }
    if (int* life = Life(actor)) *life = 0;                // it breaks
    else Delete(actor);
}

void Remove(const char* thing) {
    uint32_t number = 0;
    for (const char* p = thing; *p; ++p) number = *p >= '0' && *p <= '9' ? number * 10 + static_cast<uint32_t>(*p - '0') : 0;
    g_Told.Mark(number);
    const botw::Text flag(thing);                          // so that it doesn't come back when this part of the world is loaded again
    base::Call<bool(bool, const botw::Text*, bool)>(game::setBoolByKey)(true, &flag, false);
    uintptr_t actor = 0;
    Each([&](uintptr_t a) { if (Number(a) == number) actor = a; });
    if (actor) RemoveActor(actor);
    else g_Awaited[g_NextAwaited++ % 256] = {number, base::Ticks()};
}

void Awaited() {
    const uint64_t now = base::Ticks();
    uintptr_t found[16];
    unsigned n = 0, waiting = 0;
    for (auto& w : g_Awaited) { if (w.number && now - w.since > 600 * kSecond) w.number = 0; waiting += w.number != 0; }
    if (!waiting) return;
    Each([&](uintptr_t a) {
        if (const uint32_t number = Number(a)) for (auto& w : g_Awaited) if (w.number == number && n < 16) { found[n++] = a; w.number = 0; }
    });
    while (n) RemoveActor(found[--n]);
}

// ---- enemies ----------------------------------------------------------------

struct Enemy {
    uint32_t number;                                       // 0: free
    int life;
    bool there, follows, posted;
    uint64_t hit, sent, since;                             // hit: by this player
    float x, y, z, turn, fromX, fromY, fromZ, fromTurn, ticks;
    char does[mp::kMaxThing];
} g_Enemies[64];
std::atomic<uint32_t> g_Still[64];                         // those that follow: they don't think for themselves

base::Hook<void(uintptr_t)> ThinkHook;
void OnThink(uintptr_t ai) {                               // on several of the game's threads
    const uintptr_t actor = Field<uintptr_t>(ai, game::Ai_actor);
    if (const uint32_t number = actor ? Number(actor) : 0) for (const auto& s : g_Still) if (s.load(std::memory_order_relaxed) == number) return;
    ThinkHook.original(ai);
}

bool Moves(const char* name) {                             // the great ones are too much for this: everyone has their own, and only their end is shared
    if (!ui::StartsWith(name, "Enemy_")) return false;
    static constexpr const char* kKinds[] = {"Bokoblin", "Moriblin", "Lizalfos", "Wizzrobe", "Chuchu", "Keese", "Octarock", "Lynel", "Giant", "Guardian", "Assassin_Junior", "Assassin_Middle"};
    for (const char* k : kKinds) if (ui::StartsWith(name + 6, k)) return true;
    return false;
}
float Around(float a) { constexpr float kPi = 3.14159265f; while (a > kPi) a -= 2 * kPi; while (a < -kPi) a += 2 * kPi; return a; }

void Follow(Enemy& e, uintptr_t actor, const Moved& h, uint64_t now) {
    if (!e.follows || h.news) {
        e.fromX = X(actor); e.fromY = Y(actor); e.fromZ = Z(actor);
        e.fromTurn = botw::TurnOf(Field<botw::Matrix>(actor, game::Actor_matrix));
        if (Squared(h.last.x - e.fromX, h.last.y - e.fromY, h.last.z - e.fromZ) > 15 * 15) { e.fromX = h.last.x; e.fromY = h.last.y; e.fromZ = h.last.z; }
        const float least = 0.1f * static_cast<float>(kSecond), took = static_cast<float>(h.heard - h.before);
        e.ticks = took > least && took < 3 * least ? took * 1.15f : least * 1.15f;
        e.since = now;
        if (h.last.does[0] && !ui::Eq(h.last.does, e.does)) Do(actor, h.last.does);
        Copy(e.does, h.last.does);
    }
    float k = static_cast<float>(now - e.since) / e.ticks;
    if (k > 1) k = 1;
    const botw::Matrix at = botw::Standing(e.fromX + (h.last.x - e.fromX) * k, e.fromY + (h.last.y - e.fromY) * k, e.fromZ + (h.last.z - e.fromZ) * k,
        Around(e.fromTurn + Around(h.last.turn - e.fromTurn) * k));
    base::Call<void(uintptr_t, const botw::Matrix*, bool, bool)>(game::Actor_setMtx)(actor, &at, true, true);
}

void SetLife(Enemy& e, uintptr_t actor, int to) {          // not to 0: that it is dead is told by itself
    int* life = Life(actor);
    if (life && to < *life && *life > 0) *life = to > 0 ? to : 1;
    if (life) e.life = *life;
}

void Enemies(const botw::Matrix& link) {
    static mp::Mob s_Tell[mp::kMaxMobs];
    players::Seen seen[16];
    const unsigned others = Shared() ? players::Near(seen) : 0;
    const uint64_t now = base::Ticks();
    unsigned tell = 0;
    for (Enemy& e : g_Enemies) e.there = false;
    if (others) Each([&](uintptr_t a) {
        const uint32_t number = Number(a);
        if (!number || !Moves(Name(a)) || g_Told.Has(number)) return;
        const float far = Far(a, link.X(), link.Y(), link.Z());
        if (far > 100 * 100) return;
        const int* life = Life(a);
        if (!life || *life <= 0) return;
        Enemy *e = nullptr, *unused = nullptr;
        for (Enemy& x : g_Enemies) { if (x.number == number) e = &x; if (!x.number) unused = &x; }
        if (!e) { if (!unused) return; e = unused; *e = {}; e->number = number; e->life = *life; }
        e->there = true;
        if (*life < e->life) {                             // nobody but this player's game can have done that
            g_Client->Hit(number, static_cast<uint16_t>(e->life - *life));
            e->hit = now;
        }
        e->life = *life;
        Moved h{};
        {
            mp::Lock l(g_Busy);
            for (Moved& m : g_Heard) if (m.number == number) { h = m; m.news = false; }
        }
        const bool ours = e->hit && now - e->hit < kSecond * 7 / 10;
        const bool follows = h.number && now - h.heard < kSecond * 6 / 10 && !ours;
        bool ask = ours;
        if (follows) {
            if (h.news && (!e->hit || now - e->hit > 2 * kSecond)) SetLife(*e, a, h.last.life);
            Follow(*e, a, h, now);
            for (unsigned i = 0; i < others; ++i) if (seen[i].number == h.whose) {
                const float x = X(a) - seen[i].x, y = Y(a) - seen[i].y, z = Z(a) - seen[i].z;
                ask = far * 2.25f + 9 < Squared(x, y, z);  // clearly nearer to this player
            }
        } else if (e->follows) e->does[0] = 0;
        e->follows = follows;
        g_Still[e - g_Enemies] = follows ? number : 0;
        if ((follows && !ask) || now - e->sent < kSecond / 10 || tell == mp::kMaxMobs) return;
        e->sent = now;
        mp::Mob& m = s_Tell[tell++];
        m.number = number; m.x = X(a); m.y = Y(a); m.z = Z(a);
        m.turn = botw::TurnOf(Field<botw::Matrix>(a, game::Actor_matrix));
        m.life = static_cast<uint16_t>(*life > 65535 ? 65535 : *life);
        m.mine = ask;
        Copy(m.does, Does(a));
    });
#if MOD_DEV
    static uint64_t s_Said = 0;
    if (now - s_Said > 2 * kSecond) {
        s_Said = now;
        for (const Enemy& e : g_Enemies) if (e.number && e.there) Each([&](uintptr_t a) { if (Number(a) == e.number) base::Log("enemy %u %s %.1f %.1f %.1f life %d %s", e.number, e.follows ? "follows" : "ours", X(a), Y(a), Z(a), e.life, Does(a)); });
    }
#endif
    for (Enemy& e : g_Enemies) if (e.number && !e.there) { g_Still[&e - g_Enemies] = 0; e.number = 0; }
    g_Client->Mobs(s_Tell, tell);
}

// ---- what lies around -------------------------------------------------------

struct Loose {
    enum : uint8_t { kFree, kOurs, kTheirs } state;        // kOurs: this game made it, else it is a copy
    uint32_t told, number;                                 // ours for it, 0: not told yet; the server's, 0: not known yet
    uintptr_t actor;
    mp::Thing thing;
    uint64_t still, retell, again;
    int had;                                               // a weapon Link held: how many of these he had then
    bool there, made, was;
    botw::Puppet copy;
} g_Loose[320];
struct { uintptr_t actor; bool there; } g_Known[256];      // lying around by themselves: everyone has their own
uint32_t g_NextTold = 1;

void Free(Loose& l) {
    if (l.state == Loose::kTheirs) l.copy.Remove();
    l.state = Loose::kFree;                                // used again once the copy is gone, too
    l.actor = 0;
}

void Place(Loose& l) {                                     // as it lies now
    players::MapHere(l.thing.at.map);
    l.thing.at.x = X(l.actor); l.thing.at.y = Y(l.actor); l.thing.at.z = Z(l.actor);
    l.thing.at.turn = botw::TurnOf(Field<botw::Matrix>(l.actor, game::Actor_matrix));
    l.thing.at.motion = mp::kStand;
    const int* life = IsWeapon(l.actor) ? Life(l.actor) : nullptr;
    l.thing.life = life && *life > 0 ? static_cast<uint32_t>(*life) : 0;
    l.thing.power = life ? Field<uint32_t>(l.actor, game::Weapon_power) : 0;
    l.thing.powerBy = life ? Field<uint32_t>(l.actor, game::Weapon_power + 4) : 0;
}

void LookAround(const botw::Matrix& link, const uintptr_t (&ended)[32]) {
    static struct { uintptr_t actor; uint64_t at; int had; } s_InHand[8];  // weapons Link had: thrown ones land far away
    static unsigned s_Next = 0;
    const uintptr_t me = botw::LinkActor();
    const uint64_t now = base::Ticks();
    float box[4][3];                                       // what Link holds in his arms has one of these around it
    unsigned boxes = 0;
    // What falls from him when he dies is his again as soon as the game goes on from the last save.
    const int* life = me ? Life(me) : nullptr;
    const bool dead = !life || *life <= 0;
    if (dead) {
        for (auto& h : s_InHand) h.actor = 0;
        for (Loose& l : g_Loose) if (l.state == Loose::kOurs && !l.told) Free(l);
    }
    for (Loose& l : g_Loose) l.there = false;
    for (auto& k : g_Known) k.there = false;
    Each([&](uintptr_t a) { if (boxes < 4 && ui::Eq(Name(a), "CarryBox")) { box[boxes][0] = X(a); box[boxes][1] = Y(a); box[boxes++][2] = Z(a); } });
    Each([&](uintptr_t a) {
        if (Number(a) || !mp::GoodLoose(Name(a)) || botw::LinkTwin::HasMade(a)) return;
        if (IsWeapon(a)) if (const uintptr_t holder = HolderOf(a)) {
            if (holder != me) return;
            for (auto& h : s_InHand) if (h.actor == a) { h.at = now; h.had = botw::InPouch(Name(a)); return; }
            s_InHand[s_Next++ % 8] = {a, now, botw::InPouch(Name(a))};
            return;
        }
        Loose *l = nullptr, *unused = nullptr;
        for (Loose& x : g_Loose) {
            if (x.state && x.actor == a) l = &x;
            if (!x.state && !x.copy.OnItsWay()) unused = &x;
            if (x.state == Loose::kTheirs && x.copy.OnItsWay() && ui::Eq(x.thing.name, Name(a))) return;           // it may be this one
        }
        if (l && l->state == Loose::kTheirs) return;
        if (!l) {
            for (auto& k : g_Known) if (k.actor == a) { k.there = true; return; }
            bool shared = Far(a, link.X(), link.Y(), link.Z()) < 3.5f * 3.5f;
            int had = 0;
            for (const auto& h : s_InHand) if (h.actor == a && now - h.at < 20 * kSecond) { shared = true; had = h.had; }
            for (const Spill& s : g_Spills) shared = shared || (s.at && now - s.at < 6 * kSecond && Far(a, s.x, s.y, s.z) < 8 * 8);
            if (dead || !shared || !unused) {
                for (auto& k : g_Known) if (!k.actor) { k.actor = a; k.there = true; return; }
                return;
            }
            l = unused;
            l->state = Loose::kOurs; l->told = l->number = 0; l->actor = a; l->still = now; l->retell = 0; l->had = had;
            Copy(l->thing.name, Name(a));
            l->thing.at.x = l->thing.at.y = l->thing.at.z = 0;
        }
        l->there = true;
        if (l->told) return;
        const float dx = X(a) - link.X(), dy = Y(a) - link.Y(), dz = Z(a) - link.Z();
        bool held = dy > 0.6f && dx * dx + dz * dz < 1.2f * 1.2f;          // shown to the player, as things are that one is given
        for (unsigned i = 0; i < boxes; ++i) held = held || Far(a, box[i][0], box[i][1], box[i][2]) < 1.2f * 1.2f;
        if (held || Far(a, l->thing.at.x, l->thing.at.y, l->thing.at.z) > 0.05f * 0.05f) { l->still = now; Place(*l); return; }
        if (now - l->still < kSecond) return;
        if (l->had && botw::InPouch(l->thing.name) >= l->had) {            // the game only lets it fall, as when Link dies: he still has it
            base::Log("not dropped, only fallen: %s", l->thing.name);
            Free(*l);
            for (auto& k : g_Known) if (!k.actor) { k.actor = a; k.there = true; break; }
            return;
        }
        Place(*l);
        l->told = g_NextTold++;
        l->retell = now;
        g_Client->Drop(l->told, l->thing);
        base::Log("dropped for all: %s, life %u, had %d, has %d", l->thing.name, l->thing.life, l->had, botw::InPouch(l->thing.name));
    });
    for (auto& k : g_Known) if (!k.there) k.actor = 0;
    for (Loose& l : g_Loose) {
        if (l.state != Loose::kOurs) continue;
        bool taken = false;
        for (uintptr_t e : ended) taken = taken || (e && e == l.actor);
        if (taken) {                                       // told once its number is known
            if (l.number) { g_Client->Taken(l.number); Free(l); }
            else if (!l.told) Free(l);
            else l.actor = 1;                              // no actor
        } else if (!l.there && l.actor != 1) {             // left behind where the world isn't loaded any more
            if (!l.told) Free(l);
            else { l.state = Loose::kTheirs; l.actor = 0; l.made = l.was = false; l.again = now; }
        } else if (l.actor != 1 && l.told && !l.number && now - l.retell > 4 * kSecond) { l.retell = now; g_Client->Drop(l.told, l.thing); }
    }
}

void Copies(const botw::Matrix& link, const uintptr_t (&ended)[32]) {      // every frame
    const uint64_t now = base::Ticks();
    unsigned here = 0;
    for (const Loose& l : g_Loose) here += l.state == Loose::kTheirs && l.made;
    for (Loose& l : g_Loose) {
        l.copy.Update();
        if (l.state != Loose::kTheirs || !l.number) continue;
        const auto& at = l.thing.at;
        const float far = Squared(at.x - link.X(), at.y - link.Y(), at.z - link.Z());
        const bool map = players::SameMap(at);
        if (l.copy.Here()) {
            l.actor = l.copy.Actor();
            if (!l.was && l.thing.life && IsWeapon(l.actor)) {
                if (int* life = Life(l.actor)) *life = static_cast<int>(l.thing.life);
                Field<uint32_t>(l.actor, game::Weapon_power) = l.thing.power;
                Field<uint32_t>(l.actor, game::Weapon_power + 4) = l.thing.powerBy;
            }
            l.was = true;
        }
        bool taken = false;
        for (uintptr_t e : ended) taken = taken || (e && l.was && e == l.actor);
        if (taken) { g_Client->Taken(l.number); base::Log("taken: %s of others", l.thing.name); l.copy.Leave(); l.state = Loose::kFree; l.actor = 0; continue; }
        if (l.was && !l.copy.Here()) { l.made = l.was = false; l.actor = 0; l.again = now + 3 * kSecond; }                 // the game has put it away
        if (l.made && l.was && (!map || far > 120 * 120)) { l.copy.Remove(); l.made = l.was = false; l.actor = 0; }
        if (!l.made && map && far < 80 * 80 && now >= l.again && here < 48 && !l.copy.OnItsWay()) {
            const botw::Matrix to = botw::Standing(at.x, at.y + 0.15f, at.z, at.turn);
            l.made = l.copy.Make(l.thing.name, to);
            if (l.made) ++here;
            else l.again = now + kSecond;
        }
    }
}

void Dropped(const News& n) {
    const bool ours = n.b == g_Client->Number();
    for (Loose& l : g_Loose) if (l.state && l.number == n.a) return;
    for (Loose& l : g_Loose) {                             // ours, also when the server tells of it after we were away
        if (!l.told || l.number || l.state == Loose::kFree || !ui::Eq(l.thing.name, n.thing.name)) continue;
        const auto &a = l.thing.at, &b = n.thing.at;
        if ((ours && l.told == n.c) || Squared(a.x - b.x, a.y - b.y, a.z - b.z) < 0.01f) {
            l.number = n.a;
            if (l.actor == 1) { g_Client->Taken(n.a); Free(l); }
            return;
        }
    }
    if (ours) return;                                      // told twice
    for (Loose& l : g_Loose) {
        if (l.state || l.copy.OnItsWay()) continue;
        l.state = Loose::kTheirs; l.told = 0; l.number = n.a; l.actor = 0; l.thing = n.thing; l.made = l.was = false; l.again = 0;
        base::Log("someone dropped %s, life %u", l.thing.name, l.thing.life);
        return;
    }
}

// -----------------------------------------------------------------------------

void Take(const News& n) {
    if (n.kind == News::kRules) {                          // joined anew: what lies around is told again
        for (Loose& l : g_Loose) {
            if (l.state == Loose::kTheirs) Free(l);
            else if (l.state) { l.number = 0; l.retell = base::Ticks(); }
        }
    } else if (n.kind == News::kHit) {
        for (Enemy& e : g_Enemies) if (n.a && e.number == n.a) Each([&](uintptr_t a) { if (Number(a) == n.a) SetLife(e, a, e.life - static_cast<int>(n.b)); });
    } else if (n.kind == News::kDropped) Dropped(n);
    else for (Loose& l : g_Loose) {
        if (!l.state || l.number != n.a) continue;
        const uintptr_t ours = l.state == Loose::kOurs && l.actor != 1 ? l.actor : 0;
        Free(l);
        if (ours) Each([&](uintptr_t a) { if (a == ours && !Number(a)) Delete(a); });
    }
}

void OnFrame() {
    static News s_Now;
    static uintptr_t s_Ended[32];
    static unsigned s_Frame = 0;
    static uint64_t s_Since = 0;
    botw::Matrix link;
    if (!botw::Link(link)) { for (auto& s : g_Still) s = 0; s_Since = 0; return; }
    if (!s_Since) s_Since = base::Ticks();
    for (unsigned i = 0; i < 32; ++i) s_Ended[i] = g_Ended[i].exchange(0);
    if (base::Ticks() - s_Since > kSecond) {               // the game settles first
        for (int i = 0; i < 64; ++i) {
            { mp::Lock l(g_Busy); if (g_NewsOut == g_NewsIn) break; s_Now = g_News[g_NewsOut++ % 512]; }
            Take(s_Now);
        }
        if (++s_Frame % 8 == 0) Awaited();
        for (int i = 0; i < 4; ++i) {
            char thing[mp::kMaxChest];
            { mp::Lock l(g_Busy); if (g_GoneOut == g_GoneIn) break; Copy(thing, g_Gone[g_GoneOut++ % 8192].name); }
            Remove(thing);
        }
    }
    Enemies(link);
    Copies(link, s_Ended);                                 // before looking around, so that they are known there
    if (Shared()) {
        // Whatever has ended is only known now: both have to see it before it is forgotten.
        static uintptr_t s_Kept[32];
        for (unsigned i = 0; i < 32; ++i) if (s_Ended[i]) s_Kept[i] = s_Ended[i];
        if (s_Frame % 3 == 0) { LookAround(link, s_Kept); for (auto& k : s_Kept) k = 0; }
    }
}

}  // namespace

uint8_t Rules() { return g_Client && g_Client->Now() == mp::State::Online ? g_Rules.load() : 0; }

void Start(mp::Client& client) {
    g_Client = &client;
    client.setup.world = &g_Tell;
    TakenHook.Set(game::Actor_emitTakenAndGone, OnTaken);
    KilledHook.Set(game::Actor_deleteKilled, OnKilled);
    DropsHook.Set(game::createDrops, OnDrops);
    ThinkHook.Set(game::RootAi_calc, OnThink);
    botw::AskBeforeChests(MayOpen);
    botw::OnFrame(OnFrame);
}

}  // namespace shared_world
