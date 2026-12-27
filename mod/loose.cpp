#include "loose.hpp"
#include "actors.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "botw/items.hpp"
#include "botw/link_twin.hpp"
#include "botw/puppet.hpp"
#include "players.hpp"
#include "shared_world.hpp"

namespace loose {
namespace {

using namespace actors;
constexpr uint64_t kSecond = base::kTicksPerSecond;
constexpr uint64_t kAgain = 4 * kSecond;                   // no answer for that long: the server is told again
constexpr uint64_t kNoNumber = 10 * kAgain;                // it has ended, and the server still hasn't said its number: nobody has heard of it
constexpr uint64_t kListed = 6 * kSecond;                  // after joining anew the server has told of everything by then
constexpr float kShow = 80, kHide = 120;                   // metres: where copies are made, and put away
constexpr unsigned kMostCopies = 48;                       // at once: each is an actor of the game

mp::Client* g_Client = nullptr;

// The life of one:
//   kOurs     it lies in this game's world. told 0: not yet, it may still be rolling. Then told, and once the server has answered it has a number.
//             If the part of the world it lies in is put away, it becomes kTheirs.
//   kTheirs   the server's word for it is all there is. When Link comes near, a copy is made; it goes again when he is far.
//   kFree     someone has it. The place is used again.
struct Loose {
    enum State : uint8_t { kFree, kOurs, kTheirs } state;        // kOurs: this game made it, else it is a copy
    uint32_t told, number;                                 // ours for it, 0: not told yet; the server's, 0: not known yet
    uintptr_t actor;                                       // 0: none is here
    mp::Thing thing;
    int had;                                               // a weapon Link held: how many of these he had then
    bool ended;                                            // its actor is: Link has it, or it is broken
    bool there;                                            // LookAround() has seen it this time
    bool made, was;                                        // the copy: asked for, and has been here
    bool listed;                                           // the server has it, as far as we know
    uint64_t still, retell, again, anew;                   // when: it last moved; it was told; a copy may be made; we joined anew
    botw::Puppet copy;
} g_All[mp::kMaxLoose + 20];
uint32_t g_NextTold = 1;
struct { uintptr_t actor; bool there; } g_Known[256];      // lying around by themselves: everyone has their own

std::atomic<uintptr_t> g_Ended[32];
std::atomic<unsigned> g_NextEnded{0};
struct Spill { Spot at; uint64_t when; } g_Spills[8];      // several threads write these
unsigned g_NextSpill = 0;
std::atomic_flag g_SpillsBusy = ATOMIC_FLAG_INIT;

void Free(Loose& l) {
    if (l.state == Loose::kTheirs) l.copy.Remove();
    l.state = Loose::kFree;                                // used again once the copy is gone, too
    l.actor = 0;
}
void Vanish(Loose& l) {                                    // someone else has it
    const uintptr_t ours = l.state == Loose::kOurs ? l.actor : 0;
    Free(l);
    if (!ours) return;
    bool here = false;                                     // another may have its place in memory by now
    botw::EachActor([&](uintptr_t a) { here = here || (a == ours && !botw::MapNumberOf(a)); });
    if (here) botw::RemoveActor(ours);
}
void Begin(Loose& l, Loose::State state) {
    l.state = state;
    l.told = l.number = 0;
    l.actor = 0;
    l.had = 0;
    l.ended = l.there = l.made = l.was = false;
    l.listed = true;
    l.still = l.retell = l.again = l.anew = 0;
}

void Ignore(uintptr_t actor) {
    for (const auto& k : g_Known) if (k.actor == actor) return;
    for (auto& k : g_Known) if (!k.actor) { k.actor = actor; k.there = true; return; }
}

void Place(Loose& l) {                                     // as it lies now
    auto& at = l.thing.at;
    const botw::Matrix& m = botw::PlaceOf(l.actor);
    players::MapHere(at.map);
    at.x = m.X(); at.y = m.Y(); at.z = m.Z();
    at.turn = botw::TurnOf(m);
    at.motion = mp::kStand;
    l.thing.life = l.thing.power = l.thing.powerBy = 0;
    if (!IsWeapon(l.actor)) return;
    const int* life = botw::LifeOf(l.actor);
    const botw::Bonus& bonus = botw::BonusOf(l.actor);
    if (!life) return;
    l.thing.life = *life > 0 ? static_cast<uint32_t>(*life) : 0;
    l.thing.power = bonus.kinds;
    l.thing.powerBy = bonus.much;
}

// ---- what this game has left behind ------------------------------------------

struct Around {
    Spot link;
    uintptr_t me;
    uint64_t now;
    bool dead;
    Spot boxes[4];                                         // what Link holds in his arms has one of these around it
    unsigned boxCount;
};

struct InHand { uintptr_t actor; uint64_t at; int had; } g_InHand[8];          // weapons Link had: thrown ones land far away
unsigned g_NextInHand = 0;

bool IsHeld(uintptr_t a, const Around& r) {                // a weapon in someone's hands
    const uintptr_t holder = IsWeapon(a) ? botw::HolderOf(a) : 0;
    if (holder != r.me) return holder != 0;
    const InHand now{a, r.now, botw::InPouch(botw::NameOf(a))};
    for (InHand& h : g_InHand) if (h.actor == a) { h = now; return true; }
    g_InHand[g_NextInHand++ % 8] = now;
    return true;
}

// Whatever isn't from the map and wasn't there at the last look is new. That alone doesn't mean dropped: the game also puts things there by itself.
// Whether something new comes from this player: it is close to Link, or he has held it, or something has just left it behind here.
bool IsOurs(uintptr_t a, const Around& r, int& had) {
    const Spot at = Of(a);
    for (const InHand& h : g_InHand) if (h.actor == a && r.now - h.at < 20 * kSecond) { had = h.had; return true; }
    constexpr float kArm = 3.5f, kScatter = 8;             // metres: as far as he lays things down, and as far as they fly out of something
    if (at.Far(r.link) < kArm * kArm) return true;
    mp::Lock l(g_SpillsBusy);
    for (const Spill& s : g_Spills) if (s.when && r.now - s.when < 6 * kSecond && at.Far(s.at) < kScatter * kScatter) return true;
    return false;
}

bool IsShown(const Spot& at, const Around& r) {            // carried, or held up as things are that Link is given
    const float x = at.x - r.link.x, z = at.z - r.link.z;
    bool shown = at.y - r.link.y > 0.6f && x * x + z * z < 1.2f * 1.2f;
    for (unsigned i = 0; i < r.boxCount; ++i) shown = shown || at.Far(r.boxes[i]) < 1.2f * 1.2f;
    return shown;
}

void TellOnceStill(Loose& l, uintptr_t a, const Around& r) {
    const Spot at = Of(a);
    if (IsShown(at, r) || at.Far(Of(l.thing.at)) > 0.05f * 0.05f) { l.still = r.now; Place(l); return; }
    if (r.now - l.still < kSecond) return;
    const int has = botw::InPouch(l.thing.name);
    if (l.had && has >= l.had) {                           // the game only lets it fall, as when Link dies: he still has it
        base::Log("not dropped, only fallen: %s", l.thing.name);
        Free(l);
        Ignore(a);
        return;
    }
    Place(l);
    l.told = g_NextTold++;
    l.retell = r.now;
    g_Client->Drop(l.told, l.thing);
    base::Log("dropped for all: %s, life %u, had %d, has %d", l.thing.name, l.thing.life, l.had, has);
}

void LookAt(uintptr_t a, const Around& r) {
    const char* name = botw::NameOf(a);
    if (botw::MapNumberOf(a) || !mp::GoodLoose(name) || botw::LinkTwin::HasMade(a) || IsHeld(a, r)) return;
    Loose *l = nullptr, *unused = nullptr;
    for (Loose& x : g_All) {
        if (x.state && x.actor == a) l = &x;
        if (!x.state && !x.copy.OnItsWay()) unused = &x;
        if (x.state == Loose::kTheirs && x.copy.OnItsWay() && ui::Eq(x.thing.name, name)) return;      // it may be this one
    }
    if (!l) {
        for (auto& k : g_Known) if (k.actor == a) { k.there = true; return; }
        int had = 0;
        if (r.dead || !IsOurs(a, r, had) || !unused) return Ignore(a);
        l = unused;
        Begin(*l, Loose::kOurs);
        l->actor = a;
        l->had = had;
        l->still = r.now;
        mp::Copy(l->thing.name, name);
        l->thing.at = {};
    }
    l->there = true;
    if (l->state == Loose::kOurs && !l->told) TellOnceStill(*l, a, r);
}

void Follow(Loose& l, uint64_t now) {                      // what has become of one of ours
    if (l.ended) {
        l.actor = 0;
        if (l.number) { g_Client->Taken(l.number); Free(l); }              // else it is told once its number is known
        else if (!l.told || now - l.retell > kNoNumber) Free(l);
    } else if (!l.there) {                                 // left behind where the world isn't loaded any more: a copy from now on
        if (!l.told) return Free(l);
        l.state = Loose::kTheirs;
        l.actor = 0;
        l.made = l.was = false;
        l.again = now;
    } else if (l.told && !l.number && now - l.retell > kAgain) {
        l.retell = now;
        g_Client->Drop(l.told, l.thing);
    }
}

// Every third frame: finds what is new, tells of it once it lies still, and notices what has become of the things of this game.
void LookAround(const botw::Matrix& link) {
    Around r{Of(link), botw::LinkActor(), base::Ticks(), false, {}, 0};
    // What falls from him when he dies is his again as soon as the game goes on from the last save.
    const int* life = r.me ? botw::LifeOf(r.me) : nullptr;
    r.dead = !life || *life <= 0;
    if (r.dead) {
        for (InHand& h : g_InHand) h.actor = 0;
        for (Loose& l : g_All) if (l.state == Loose::kOurs && !l.told) Free(l);
    }
    for (Loose& l : g_All) l.there = false;
    for (auto& k : g_Known) k.there = false;
    botw::EachActor([&](uintptr_t a) { if (r.boxCount < 4 && ui::Eq(botw::NameOf(a), "CarryBox")) r.boxes[r.boxCount++] = Of(a); });
    botw::EachActor([&](uintptr_t a) { LookAt(a, r); });
    for (auto& k : g_Known) if (!k.there) k.actor = 0;
    for (Loose& l : g_All) if (l.state == Loose::kOurs) Follow(l, r.now);
}

// ---- copies of what others have left behind ----------------------------------

void Arrive(Loose& l) {
    if (!l.was && l.thing.life && IsWeapon(l.actor)) {
        if (int* life = botw::LifeOf(l.actor)) *life = static_cast<int>(l.thing.life);
        botw::BonusOf(l.actor) = {l.thing.power, l.thing.powerBy};
    }
    l.was = true;
}

void Copy(Loose& l, const Spot& link, uint64_t now, unsigned& copies) {
    const auto& at = l.thing.at;
    const float far = Of(at).Far(link);
    const bool map = players::SameMap(at);
    if (l.ended) {
        base::Log("taken: %s of others", l.thing.name);
        if (l.number) g_Client->Taken(l.number);
        l.copy.Leave();
        l.state = Loose::kFree;
        l.actor = 0;
        return;
    }
    if (l.was && !l.copy.Here()) { l.made = l.was = false; l.actor = 0; l.again = now + 3 * kSecond; }        // the game has put it away
    if (l.was && (!map || far > kHide * kHide)) { l.copy.Remove(); l.made = l.was = false; l.actor = 0; }
    if (l.made || !map || far > kShow * kShow || now < l.again || copies >= kMostCopies || l.copy.OnItsWay()) return;
    l.made = l.copy.Make(l.thing.name, botw::Standing(at.x, at.y + 0.15f, at.z, at.turn));
    if (l.made) ++copies;
    else l.again = now + kSecond;
}

void Dropped(const NewsItem& n) {
    const bool ours = n.who == g_Client->Number();
    for (Loose& l : g_All) if (l.state && l.number == n.number) { l.listed = true; return; }
    for (Loose& l : g_All) {                               // ours, also when the server tells of it after we were away
        if (!l.state || !l.told || l.number || !ui::Eq(l.thing.name, n.thing.name)) continue;
        if (!(ours && l.told == n.theirs) && Of(l.thing.at).Far(Of(n.thing.at)) > 0.1f * 0.1f) continue;
        l.number = n.number;
        l.listed = true;
        return;
    }
    if (ours) return;                                      // told twice
    for (Loose& l : g_All) {
        if (l.state || l.copy.OnItsWay()) continue;
        Begin(l, Loose::kTheirs);
        l.number = n.number;
        l.thing = n.thing;
        base::Log("someone dropped %s, life %u", l.thing.name, l.thing.life);
        return;
    }
    base::Log("no room for one more thing: %s", n.thing.name);
}

void Anew(bool sameWorld) {
    const uint64_t now = base::Ticks();
    for (Loose& l : g_All) {
        if (!l.state) continue;
        if (!sameWorld) l.number = 0;
        if (l.state == Loose::kTheirs && !l.number) { Free(l); continue; }
        l.listed = !l.number;                              // else someone may have taken it while we were away
        l.anew = l.retell = now;
    }
}

}  // namespace

void Ended(uintptr_t actor) { if (mp::GoodLoose(botw::NameOf(actor))) g_Ended[g_NextEnded++ % 32] = actor; }
void Spilled(uintptr_t actor) {
    mp::Lock l(g_SpillsBusy);
    g_Spills[g_NextSpill++ % 8] = {Of(actor), base::Ticks()};
}

void Take(const NewsItem& n) {
    if (n.kind == NewsItem::kAnew) Anew(n.sameWorld);
    else if (n.kind == NewsItem::kDropped) Dropped(n);
    else for (Loose& l : g_All) if (l.state && l.number == n.number) Vanish(l);
}

void Frame(const botw::Matrix& link) {
    static unsigned s_Frame = 0;
    const uint64_t now = base::Ticks();
    unsigned copies = 0;
    for (Loose& l : g_All) {
        l.copy.Update();
        if (l.state != Loose::kTheirs) continue;
        copies += l.made;
        if (l.copy.Here()) { l.actor = l.copy.Actor(); Arrive(l); }
    }
    for (auto& e : g_Ended) {
        const uintptr_t actor = e.exchange(0);
        if (!actor) continue;
        for (Loose& l : g_All) if (l.state && l.actor == actor) l.ended = true;
        Ignore(actor);                                     // it can lie there for as long as the game shows what Link has got: that is no new one
    }
    for (Loose& l : g_All) {
        if (l.state && !l.listed && now - l.anew > kListed) { base::Log("gone while we were away: %s", l.thing.name); Vanish(l); }
        if (l.state == Loose::kTheirs && l.number) Copy(l, Of(link), now, copies);
    }
    if (shared_world::Shared() && ++s_Frame % 3 == 0) LookAround(link);
}

void Start(mp::Client& client) { g_Client = &client; }

}  // namespace loose
