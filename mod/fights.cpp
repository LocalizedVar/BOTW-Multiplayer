#include "fights.hpp"
#include <atomic>
#include "actors.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "botw/link_twin.hpp"
#include "botw/world.hpp"
#include "help.hpp"
#include "players.hpp"
#include "shared_world.hpp"
#include "ui/text_util.hpp"

namespace fights {
namespace {

using namespace actors;
constexpr uint64_t kSecond = base::kTicksPerSecond;
using players::kMostSeen;
// Weapons are made for enemies with many more hearts than a Link has.
constexpr int kWeaker = 3;

mp::Client* g_Client = nullptr;
void (*g_Show)(const char*) = nullptr;
std::atomic<bool> g_SomeoneNear{false};

struct { uint32_t who; uint16_t quarters; bool down; } g_Blows[16];
unsigned g_In = 0, g_Out = 0;
std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;

bool On() { return (shared_world::Rules() & mp::kPvP) != 0; }
bool MaySlowTime() { return !On() || (shared_world::Rules() & mp::kPvPSlowTime) || !g_SomeoneNear; }      // others wouldn't be slower

// How hard the weapon in Link's hands hits, with what is special about it.
int PowerOf(const char* weapon) {
    int power = botw::ItemValue(weapon, "attackPower");
    const uintptr_t me = botw::LinkActor();
    botw::EachActor([&](uintptr_t a) {
        if (botw::MapNumberOf(a) || !ui::Eq(botw::NameOf(a), weapon) || botw::HolderOf(a) != me) return;
        const botw::Bonus& bonus = botw::BonusOf(a);
        constexpr uint32_t kAttack = 1, kMost = 200;       // other bonuses aren't in points of attack, and no real one is that high
        if (bonus.kinds & kAttack && bonus.much < kMost) power += static_cast<int>(bonus.much);
    });
    return power;
}

// Whether something that way is in front of him: `least` is the cosine of the angle.
bool InFront(const botw::Matrix& link, float x, float z, float least) {
    const float fx = link.m[0][2], fz = link.m[2][2], along = x * fx + z * fz, all = (x * x + z * z) * (fx * fx + fz * fz);
    return along * __builtin_fabsf(along) >= least * __builtin_fabsf(least) * all;
}

void Hit(const players::Seen& s, int power, bool down) {
    int quarters = power / kWeaker;
    if (quarters < 1) quarters = 1;
    g_Client->Strike(s.number, static_cast<uint16_t>(quarters), down);
    base::Log("hit player %u, %d quarters%s", s.number, quarters, down ? ", hard" : "");
}

// How far a weapon reaches, in metres, and how far to the side: the cosine of the angle, less than -1 is all around.
// Chosen, not read from the game: a spear thrusts far and narrow, the others sweep.
struct Reach { float metres, least; };
constexpr Reach kSword{2.4f, 0.3f}, kLarge{3.0f, 0.3f}, kSpear{3.4f, 0.82f};
constexpr float kAllAround = -2;

// Everyone in reach is hit once per blow.
void Swing(const botw::Matrix& link, const players::Seen* seen, unsigned n) {
    static uint64_t s_Since = 0;
    static uint32_t s_Hit[kMostSeen];
    static unsigned s_Hits = 0;
    static char s_Does[48] = {};
    if (!botw::LinkAttacks()) { s_Since = 0; return; }
    const uint64_t now = base::Ticks();
    const char* does = botw::AnimationOf(botw::LinkActor());
    if (!s_Since || !ui::Eq(does, s_Does)) {               // the next blow of a row has another animation
        s_Since = now;
        s_Hits = 0;
        mp::Copy(s_Does, does);
    }
    if (now - s_Since < kSecond / 8) return;               // it only begins
    botw::Look look;
    if (!botw::LinkLook(look) || !look.weapon[0][0] || !ui::StartsWith(does, "Cut")) return;       // aiming a bow counts as an attack, too
    const bool spear = ui::StartsWith(look.weapon[0], "Weapon_Spear"), large = ui::StartsWith(look.weapon[0], "Weapon_Lsword");
    const bool spin = botw::LinkSpins();
    const Reach& reach = spear ? kSpear : large ? kLarge : kSword;
    const float least = spin ? kAllAround : reach.least;
    for (unsigned i = 0; i < n; ++i) {
        const float x = seen[i].x - link.X(), y = seen[i].y - link.Y(), z = seen[i].z - link.Z();
        bool had = s_Hits >= kMostSeen;
        for (unsigned k = 0; k < s_Hits; ++k) had = had || s_Hit[k] == seen[i].number;
        const float far = x * x + z * z;
        if (had || far > reach.metres * reach.metres || y > 2 || y < -2 || (far > 0.5f && !InFront(link, x, z, least))) continue;
        s_Hit[s_Hits++] = seen[i].number;
        Hit(seen[i], PowerOf(look.weapon[0]), spin || large);
    }
}

// An arrow in the air. `ours`: Link has shot it. `there`: seen in this frame. `done`: it has hit someone.
struct Arrow { uintptr_t actor; float x, y, z, dx, dy, dz; int power; bool ours, there, done, bomb; };

// How big a player is for an arrow: round, from the feet to a little above the head.
constexpr float kRadius = 0.55f, kFeet = -0.2f, kHead = 1.9f;

void Through(Arrow& a, float dx, float dy, float dz, const players::Seen* seen, unsigned n) {
    for (unsigned i = 0; i < n && !a.done; ++i) {
        float t = ((seen[i].x - a.x) * dx + (seen[i].z - a.z) * dz) / (dx * dx + dz * dz + 0.0001f);
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        const float x = a.x + dx * t - seen[i].x, z = a.z + dz * t - seen[i].z, y = a.y + dy * t - seen[i].y;
        if (x * x + z * z > kRadius * kRadius || y < kFeet || y > kHead) continue;
        a.done = true;
        Hit(seen[i], a.power, a.bomb);
    }
}

// Whether one of Link's goes through someone on its way since the last frame. One that has just ended would have gone on as before.
void Arrows(const botw::Matrix& link, const players::Seen* seen, unsigned n) {
    static Arrow s_All[24];
    static constexpr const char* kKinds[] = {"NormalArrow", "FireArrow", "IceArrow", "ElectricArrow", "BombArrow_A", "AncientArrow", "BrightArrow"};
    for (Arrow& a : s_All) a.there = false;
    botw::EachActor([&](uintptr_t actor) {
        if (botw::MapNumberOf(actor)) return;
        const char* name = botw::NameOf(actor);
        bool arrow = false;
        for (const char* k : kKinds) arrow = arrow || ui::Eq(name, k);
        if (!arrow) return;
        const auto [x, y, z] = Of(actor);
        Arrow *a = nullptr, *unused = nullptr;
        for (Arrow& e : s_All) { if (e.actor == actor) a = &e; if (!e.actor) unused = &e; }
        if (!a) {
            if (!unused) return;
            botw::Look look;
            const int bow = botw::LinkLook(look) && look.weapon[2][0] ? PowerOf(look.weapon[2]) : 5;
            *unused = {actor,
                       x,
                       y,
                       z,
                       0,
                       0,
                       0,
                       bow + botw::ItemValue(name, "attackPower"),
                       Squared(x - link.X(), y - link.Y(), z - link.Z()) < 3 * 3,          // ours: enemies' begin elsewhere
                       true,
                       false,
                       ui::StartsWith(name, "Bomb")};
            return;
        }
        a->there = true;
        const float dx = x - a->x, dy = y - a->y, dz = z - a->z, way = Squared(dx, dy, dz);
        // Metres in one frame. Slower than any flies: it is still on the bow, or stuck. Further than any: another has its place in memory by now.
        const bool flies = way > 0.35f * 0.35f && way < 40 * 40;
        if (a->ours && !a->done && flies) Through(*a, dx, dy, dz, seen, n);
        a->x = x; a->y = y; a->z = z;
        a->dx = flies ? dx : 0; a->dy = flies ? dy : 0; a->dz = flies ? dz : 0;
    });
    for (Arrow& a : s_All) {
        if (a.there || !a.actor) continue;
        if (a.ours && !a.done && (a.dx != 0 || a.dz != 0)) Through(a, a.dx, a.dy, a.dz, seen, n);
        a.actor = 0;
    }
}

void Suffer(const botw::Matrix& link, const players::Seen* seen, unsigned n) {
    for (;;) {
        uint32_t who; int quarters; bool down;
        { mp::Lock l(g_Busy); if (g_Out == g_In) return; const auto& b = g_Blows[g_Out++ % 16]; who = b.who; quarters = b.quarters; down = b.down; }
        const int* life = botw::LifeOf(botw::LinkActor());
        const int before = life ? *life : 0;
        if (before <= 0) continue;                         // he lies there already
        if (botw::LinkGuards()) {
            bool front = false;
            for (unsigned i = 0; i < n; ++i) front = front || (seen[i].number == who && InFront(link, seen[i].x - link.X(), seen[i].z - link.Z(), 0.25f));
            if (front) { base::Log("a blow of player %u was blocked", who); continue; }
        }
        botw::Look look;
        int defence = 0;
        if (botw::LinkLook(look)) for (int i = 0; i < 3; ++i) if (look.clothes[i][0]) defence += botw::ItemValue(look.clothes[i], "armorDefenceAddLevel");
        quarters -= defence / kWeaker;
        if (quarters < 1) quarters = 1;
        help::HurtBy(who);
        botw::HurtLink(quarters, down);
        base::Log("player %u hits us: %d quarters of %d", who, quarters, before);
        char name[mp::kMaxName + 1];
        if (quarters >= before && g_Client->NameOf(who, name)) g_Show(ui::Str<64>().Add(name).Add(" has beaten you").s);
    }
}

void OnFrame() {
    botw::Matrix link;
    players::Seen seen[kMostSeen];
    if (!botw::Link(link) || !On()) { g_SomeoneNear = false; mp::Lock l(g_Busy); g_Out = g_In; return; }
    const unsigned n = players::Near(seen);
    bool nearby = false;
    for (unsigned i = 0; i < n; ++i) nearby = nearby || Squared(seen[i].x - link.X(), seen[i].y - link.Y(), seen[i].z - link.Z()) < 60 * 60;
    g_SomeoneNear = nearby;
    if (n) { Swing(link, seen, n); Arrows(link, seen, n); }
    Suffer(link, seen, n);
}

}  // namespace

void Struck(uint32_t who, uint16_t quarters, bool down) {
    mp::Lock l(g_Busy);
    if (g_In - g_Out < 16) g_Blows[g_In++ % 16] = {who, quarters, down};
}

void Start(mp::Client& client, void (*show)(const char*)) {
    g_Client = &client;
    g_Show = show;
    botw::AskBeforeFlurryRush(MaySlowTime);
    botw::AskBeforeBowTime(MaySlowTime);
    botw::OnFrame(OnFrame);
}

}  // namespace fights
