#include "fights.hpp"
#include <atomic>
#include "actors.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "botw/link_twin.hpp"
#include "botw/world.hpp"
#include "players.hpp"
#include "shared_world.hpp"
#include "ui/text_util.hpp"

namespace fights {
namespace {

using namespace actors;
constexpr uint64_t kSecond = base::kTicksPerSecond;
// Weapons are made for enemies with many more hearts than a Link has.
constexpr int kWeaker = 3;

mp::Client* g_Client = nullptr;
void (*g_Show)(const char*) = nullptr;
std::atomic<bool> g_SomeoneNear{false};

struct { uint32_t who; uint16_t quarters; bool down; } g_Blows[16];
unsigned g_In = 0, g_Out = 0;
std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;

bool On() { return (shared_world::Rules() & mp::kPvP) != 0; }
bool NoSlowTime() { return On() && !(shared_world::Rules() & mp::kPvPSlowTime) && g_SomeoneNear; }

base::Hook<void(uintptr_t)> FlurryHook;
void OnFlurry(uintptr_t player) {
    if (NoSlowTime()) Field<uint8_t>(player, game::Player_flurryAsked) = 0;
    FlurryHook.original(player);
}
base::Hook<bool(uintptr_t)> BowHook;
bool OnBow(uintptr_t player) {
    const bool can = BowHook.original(player);
    if (can && NoSlowTime()) return false;
    return can;
}

int FromTable(uint32_t function, const char* actor) {
    const uintptr_t info = *reinterpret_cast<const uintptr_t*>(base::Variable<uintptr_t>(game::slot_InfoData));
    return info ? base::Call<int(uintptr_t, const char*)>(function)(info, actor) : 0;
}

// How hard the weapon in Link's hands hits, with what is special about it.
int PowerOf(const char* weapon) {
    int power = FromTable(game::InfoData_getAttackPower, weapon);
    const uintptr_t me = botw::LinkActor();
    Each([&](uintptr_t a) {
        if (Number(a) || !ui::Eq(Name(a), weapon) || Virtual<uintptr_t>(a, game::Weapon_getHolder) != me) return;
        const uint32_t kind = Field<uint32_t>(a, game::Weapon_power), more = Field<uint32_t>(a, game::Weapon_power + 4);
        if (kind & 1 && more < 200) power += static_cast<int>(more);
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

// Everyone in reach is hit once per blow.
void Swing(const botw::Matrix& link, const players::Seen* seen, unsigned n) {
    static uint64_t s_Since = 0;
    static uint32_t s_Hit[16];
    static unsigned s_Hits = 0;
    static char s_Does[48] = {};
    const uintptr_t me = botw::LinkActor();
    if (!Virtual<bool>(me, game::Player_isAttackActive)) { s_Since = 0; return; }
    const uint64_t now = base::Ticks();
    const char* does = Does(me);
    if (!s_Since || !ui::Eq(does, s_Does)) {               // the next blow of a row has another animation
        s_Since = now;
        s_Hits = 0;
        unsigned i = 0;
        for (; does[i] && i + 1 < sizeof(s_Does); ++i) s_Does[i] = does[i];
        s_Does[i] = 0;
    }
    if (now - s_Since < kSecond / 8) return;               // it only begins
    botw::Look look;
    if (!botw::LinkLook(look) || !look.weapon[0][0] || !ui::StartsWith(does, "Cut")) return;       // aiming a bow counts as an attack, too
    const bool spear = ui::StartsWith(look.weapon[0], "Weapon_Spear"), large = ui::StartsWith(look.weapon[0], "Weapon_Lsword");
    const struct { const void* vtable; uintptr_t actor; } link_access = {nullptr, me};
    const bool spin = base::Call<bool(const void*)>(game::PlayerBase_isSpinAttackActive)(&link_access);
    const float reach = spear ? 3.4f : large ? 3.0f : 2.4f, least = spin ? -2.0f : spear ? 0.82f : 0.3f;
    for (unsigned i = 0; i < n; ++i) {
        const float x = seen[i].x - link.X(), y = seen[i].y - link.Y(), z = seen[i].z - link.Z();
        bool had = s_Hits >= 16;
        for (unsigned k = 0; k < s_Hits; ++k) had = had || s_Hit[k] == seen[i].number;
        const float far = x * x + z * z;
        if (had || far > reach * reach || y > 2 || y < -2 || (far > 0.5f && !InFront(link, x, z, least))) continue;
        s_Hit[s_Hits++] = seen[i].number;
        Hit(seen[i], PowerOf(look.weapon[0]), spin || large);
    }
}

// Arrows Link has shot: whether one goes through someone on its way since the last frame. One that has just ended would have gone on.
struct Arrow { uintptr_t actor; float x, y, z, dx, dy, dz; int power; bool ours, there, done, bomb; };

void Through(Arrow& a, float dx, float dy, float dz, const players::Seen* seen, unsigned n) {
    for (unsigned i = 0; i < n && !a.done; ++i) {
        float t = ((seen[i].x - a.x) * dx + (seen[i].z - a.z) * dz) / (dx * dx + dz * dz + 0.0001f);
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        const float x = a.x + dx * t - seen[i].x, z = a.z + dz * t - seen[i].z, y = a.y + dy * t - seen[i].y;
        if (x * x + z * z > 0.55f * 0.55f || y < -0.2f || y > 1.9f) continue;
        a.done = true;
        Hit(seen[i], a.power, a.bomb);
    }
}

void Arrows(const botw::Matrix& link, const players::Seen* seen, unsigned n) {
    static Arrow s_All[24];
    static constexpr const char* kKinds[] = {"NormalArrow", "FireArrow", "IceArrow", "ElectricArrow", "BombArrow_A", "AncientArrow", "BrightArrow"};
    for (Arrow& a : s_All) a.there = false;
    Each([&](uintptr_t actor) {
        if (Number(actor)) return;
        bool arrow = false;
        for (const char* k : kKinds) arrow = arrow || ui::Eq(Name(actor), k);
        if (!arrow) return;
        const float x = X(actor), y = Y(actor), z = Z(actor);
        Arrow *a = nullptr, *unused = nullptr;
        for (Arrow& e : s_All) { if (e.actor == actor) a = &e; if (!e.actor) unused = &e; }
        if (!a) {
            if (!unused) return;
            botw::Look look;
            const int bow = botw::LinkLook(look) && look.weapon[2][0] ? PowerOf(look.weapon[2]) : 5;
            *unused = {actor, x, y, z, 0, 0, 0, bow + FromTable(game::InfoData_getAttackPower, Name(actor)), Squared(x - link.X(), y - link.Y(), z - link.Z()) < 3 * 3, true, false,
                ui::StartsWith(Name(actor), "Bomb")};      // enemies' begin elsewhere
            return;
        }
        a->there = true;
        const float dx = x - a->x, dy = y - a->y, dz = z - a->z, way = Squared(dx, dy, dz);
        const bool flies = way > 0.35f * 0.35f && way < 40 * 40;           // slower than any flies: it is still on the bow, or stuck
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
        const uintptr_t me = botw::LinkActor();
        const int* life = Life(me);
        const int before = life ? *life : 0;
        if (before <= 0) continue;                         // he lies there already
        if (Virtual<bool>(me, game::Player_isGuard)) {
            bool front = false;
            for (unsigned i = 0; i < n; ++i) front = front || (seen[i].number == who && InFront(link, seen[i].x - link.X(), seen[i].z - link.Z(), 0.25f));
            if (front) { base::Log("a blow of player %u was blocked", who); continue; }
        }
        botw::Look look;
        int defence = 0;
        if (botw::LinkLook(look)) for (int i = 0; i < 3; ++i) if (look.clothes[i][0]) defence += FromTable(game::InfoData_getArmorDefence, look.clothes[i]);
        quarters -= defence / kWeaker;
        if (quarters < 1) quarters = 1;
        // As the game does it for what hurts him by itself. The level says how he takes it: 5 he flinches, 9 he falls.
        const uintptr_t damage = Virtual<uintptr_t>(me, game::Actor_getDamageMgr);
        if (damage) Virtual<bool>(damage, game::DamageMgr_addDamage, 0l, quarters, 0, 0, 1, down ? 9 : 5, 0);
        base::Log("player %u hits us: %d quarters of %d", who, quarters, before);
        char name[mp::kMaxName + 1];
        if (quarters >= before && g_Client->NameOf(who, name)) g_Show(ui::Str<64>().Add(name).Add(" has beaten you").s);
    }
}

void OnFrame() {
    botw::Matrix link;
    players::Seen seen[16];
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
    FlurryHook.Set(game::Player_checkStartFlurryRush, OnFlurry);
    BowHook.Set(game::Player_canStartBowSlowTime, OnBow);
    botw::OnFrame(OnFrame);
}

}  // namespace fights
