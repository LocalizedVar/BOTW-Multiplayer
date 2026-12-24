#include "players.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "botw/puppet.hpp"
#include "botw/world.hpp"
#include "ui/text_util.hpp"
#include "ui/widgets.hpp"

namespace players {
namespace {

constexpr const char* kActor = "Dm_Npc_Sheiker_Searcher_M_001";       // a person with no will of its own
constexpr unsigned kMost = 16;
constexpr float kAppear = 150, kVanish = 180;              // metres
constexpr float kPi = 3.14159265f;

mp::Client* g_Client = nullptr;

struct Shown {
    uint32_t number = 0, news = 0;
    bool wanted = false;
    botw::Puppet puppet;
    float x = 0, y = 0, z = 0, turn = 0;                   // where it is
    float fromX = 0, fromY = 0, fromZ = 0, fromTurn = 0;   // it goes from there to its last known place, in about the time until the next
    uint64_t since = 0;
    float ticks = 0;
    mp::Place to{};
};
Shown g_Shown[kMost];

struct Tag { float x, y, z; char name[mp::kMaxName + 1]; };
std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;                // for the tags
Tag g_Tags[kMost];
unsigned g_TagCount = 0;
uint64_t g_TagsAt = 0;

float Around(float a) { while (a > kPi) a -= 2 * kPi; while (a < -kPi) a += 2 * kPi; return a; }
float Far(float ax, float ay, float az, const botw::Matrix& b) {   // squared
    const float x = ax - b.X(), y = ay - b.Y(), z = az - b.Z();
    return x * x + y * y + z * z;
}

// In the main field the name is only the area; players see each other across its borders.
void MapHere(char (&out)[32]) {
    ui::Str<32> s;
    s.Add(botw::MapType());
    if (!ui::Eq(s.s, "MainField")) s.Ch('/').Add(botw::MapName());
    for (unsigned i = 0; i < 32; ++i) out[i] = s.s[i];
}

void TellWhereLinkIs(const botw::Matrix& link) {
    static botw::Matrix s_Last{};
    static uint64_t s_At = 0;
    static float s_Speed = 0, s_Rise = 0;
    const uint64_t now = base::Ticks();
    const float dt = static_cast<float>(now - s_At) / static_cast<float>(base::kTicksPerSecond);
    const float dx = link.X() - s_Last.X(), dy = link.Y() - s_Last.Y(), dz = link.Z() - s_Last.Z();
    if (dt > 0.001f && dt < 0.5f) {                        // a little smoothed, so that one odd frame changes nothing
        s_Speed += ((dx * dx + dz * dz) / (dt * dt) - s_Speed) * 0.3f;
        s_Rise += (dy / dt - s_Rise) * 0.3f;
    } else s_Speed = s_Rise = 0;
    s_Last = link;
    s_At = now;
    mp::Place p{};
    MapHere(p.map);
    p.x = link.X(); p.y = link.Y(); p.z = link.Z();
    p.turn = botw::TurnOf(link);
    const bool up = s_Rise > 5 || s_Rise < -5;             // steeper than one can run
    p.motion = up ? mp::kInTheAir : s_Speed < 0.25f ? mp::kStand : s_Speed < 9 ? mp::kWalk : mp::kRun;     // m/s, squared
    g_Client->At(p);
}

void Follow(Shown& s, const mp::Other& o) {
    const uint64_t now = base::Ticks();
    if (s.news != o.news) {
        const float jump = (o.place.x - s.x) * (o.place.x - s.x) + (o.place.y - s.y) * (o.place.y - s.y) + (o.place.z - s.z) * (o.place.z - s.z);
        if (!s.news || jump > 15 * 15) { s.x = o.place.x; s.y = o.place.y; s.z = o.place.z; s.turn = o.place.turn; }
        s.fromX = s.x; s.fromY = s.y; s.fromZ = s.z; s.fromTurn = s.turn;
        float t = s.since ? static_cast<float>(now - s.since) : 0;         // how long the last one took to come
        const float least = 0.066f * static_cast<float>(base::kTicksPerSecond), most = 0.25f * static_cast<float>(base::kTicksPerSecond);
        t = t < least ? least : t > most ? most : t;
        s.ticks = s.ticks > 0 ? s.ticks + (t - s.ticks) * 0.2f : t;
        s.since = now;
        s.news = o.news;
        s.to = o.place;
    }
    float k = static_cast<float>(now - s.since) / (s.ticks * 1.15f);
    if (k > 1) k = 1;
    s.x = s.fromX + (s.to.x - s.fromX) * k;
    s.y = s.fromY + (s.to.y - s.fromY) * k;
    s.z = s.fromZ + (s.to.z - s.fromZ) * k;
    s.turn = Around(s.fromTurn + Around(s.to.turn - s.fromTurn) * k);
}

void OnFrame() {
    static mp::Other s_Others[mp::kMostOthers];
    botw::Matrix link;
    const bool there = botw::Link(link);
    if (there) TellWhereLinkIs(link);
    const unsigned n = there ? g_Client->Others(s_Others, mp::kMostOthers) : 0;
    char map[32] = {};
    if (there) MapHere(map);
    for (Shown& s : g_Shown) s.wanted = false;
    unsigned tags = 0;
    static Tag s_Tags[kMost];
    for (unsigned i = 0; i < n; ++i) {
        const mp::Other& o = s_Others[i];
        if (!o.placed || !ui::Eq(o.place.map, map)) continue;
        Shown* s = nullptr;
        for (Shown& a : g_Shown) if (a.number == o.number) s = &a;
        const float far = Far(o.place.x, o.place.y, o.place.z, link), limit = s ? kVanish : kAppear;
        if (far > limit * limit) continue;
        for (Shown& a : g_Shown) if (!s && !a.number && !a.puppet.OnItsWay()) s = &a;
        if (!s) break;
        if (!s->number) { s->number = o.number; s->news = 0; s->since = 0; s->ticks = 0; base::Log("player %s comes into view", o.player); }
        s->wanted = true;
        Follow(*s, o);
        const botw::Matrix at = botw::Standing(s->x, s->y, s->z, s->turn);
        s->puppet.Update();
        if (s->puppet.Here()) {
            s->puppet.Move(at);
            s->puppet.Play(s->to.motion == mp::kRun ? "Run" : s->to.motion == mp::kWalk ? "Walk" : "Wait");
        } else if (!s->puppet.OnItsWay()) s->puppet.Make(kActor, at);
        Tag& t = s_Tags[tags++];
        t.x = s->x; t.y = s->y; t.z = s->z;
        for (unsigned k = 0; k < sizeof(t.name); ++k) t.name[k] = o.player[k];
    }
    for (Shown& s : g_Shown) {
        if (s.wanted) continue;
        s.puppet.Update();                                 // one that was still being made is removed when it is there
        if (s.number && there) { s.puppet.Remove(); s.number = 0; }        // not while the game is paused or loading
    }
    if (!there) return;
    mp::Lock l(g_Busy);
    for (unsigned i = 0; i < tags; ++i) g_Tags[i] = s_Tags[i];
    g_TagCount = tags;
    g_TagsAt = base::Ticks();
}

}  // namespace

void Start(mp::Client& client) { g_Client = &client; botw::OnFrame(OnFrame); }

void DrawNames(ui::Canvas& c) {
    static Tag s_Tags[kMost];
    unsigned n;
    {
        mp::Lock l(g_Busy);
        if (base::Ticks() - g_TagsAt > base::kTicksPerSecond / 4) return;          // paused or loading
        n = g_TagCount;
        for (unsigned i = 0; i < n; ++i) s_Tags[i] = g_Tags[i];
    }
    for (unsigned i = 0; i < n; ++i) {
        const Tag& t = s_Tags[i];
        float x, y, far;
        if (!botw::InPicture(t.x, t.y + 2.15f, t.z, x, y, far) || x < -1.1f || x > 1.1f || y < -1.1f || y > 1.1f) continue;
        const float size = far < 10 ? 26 : far > 60 ? 16 : 26 - (far - 10) * 0.2f, w = c.Width(c.fonts->body, t.name, size);
        const float px = 640 + 640 * x, py = 360 - 360 * y - size;
        c.Rect(px - w * 0.5f - 8, py - 2, w + 16, size + 6, {0, 0, 0, 0.45f});
        c.Text(c.fonts->body, px, py, size, t.name, ui::Pal::kText, ui::Align::Center);
    }
}

}  // namespace players
