#include "players.hpp"
#include "actors.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "botw/link.hpp"
#include "botw/link_twin.hpp"
#include "botw/world.hpp"
#include "hearts.hpp"
#include "ui/text_util.hpp"
#include "ui/widgets.hpp"
#include "way.hpp"

namespace players {
namespace {

constexpr float kAppear = 150, kVanish = 180;              // metres
constexpr ui::Color kHelp{1.00f, 0.35f, 0.30f, 1};
using actors::Around;

mp::Client* g_Client = nullptr;

struct Shown {
    uint32_t number = 0, news = 0;
    bool wanted = false, down = false, isFriend = false;
    botw::LinkTwin twin;
    float x = 0, y = 0, z = 0, turn = 0;                   // where it is
    float fromX = 0, fromY = 0, fromZ = 0, fromTurn = 0;   // it goes from there to its last known place, in about the time until the next
    uint64_t since = 0;
    float ticks = 0;
    mp::Place to{};
    bool posed = false;                                    // else they are too far away for the server to tell
    botw::Pose pose{}, fromPose{}, toPose{};
};
Shown g_Shown[kMostSeen];

struct Tag { float x, y, z; char name[mp::kMaxName + 1]; uint8_t team; uint16_t life, most; bool down; };
std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;                // for the tags and g_Me
Tag g_Tags[kMostSeen];
unsigned g_TagCount = 0;
Tag g_Far{};                                               // the one who is followed
mp::Place g_FarAt{};                                       // map "": nobody
uint64_t g_TagsAt = 0;
mp::Place g_Me{};                                          // map "": not in the world
std::atomic<uint32_t> g_Followed{0};

static_assert(botw::kPoseBytes <= mp::kMaxPose && sizeof(mp::Look) == sizeof(botw::Look));
template <class A, class B> void CopyLook(const A& from, B& to) {
    for (int i = 0; i < 6; ++i) { for (int k = 0; k < 40; ++k) to.clothes[i][k] = from.clothes[i][k]; to.dye[i] = from.dye[i]; }
    for (int i = 0; i < 3; ++i) for (int k = 0; k < 40; ++k) to.weapon[i][k] = from.weapon[i][k];
}

// While he changes them, one after the other is missing for a moment: only what has stayed for a while is told.
void TellWhatLinkWears() {
    static botw::Look s_Told{}, s_Last{};
    static uint64_t s_Since = 0;
    static bool s_Any = false;
    botw::Look now;
    if (!botw::LinkLook(now)) return;
    if (!botw::Same(now, s_Last)) { s_Last = now; s_Since = base::Ticks(); }
    if ((s_Any && botw::Same(now, s_Told)) || base::Ticks() - s_Since < base::kTicksPerSecond / 3) return;
    s_Told = now;
    s_Any = true;
    mp::Look look;
    CopyLook(now, look);
    g_Client->Wears(look);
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
    const bool up = s_Rise > 5 || s_Rise < -5 || botw::Gliding();          // steeper than one can run, or under the paraglider
    p.motion = up ? mp::kInTheAir : s_Speed < 0.25f ? mp::kStand : s_Speed < 9 ? mp::kWalk : mp::kRun;     // m/s, squared
    static botw::Pose s_Pose;
    uint8_t bytes[botw::kPoseBytes];
    if (!botw::LinkPose(s_Pose)) { g_Client->At(p); return; }
    botw::pose::Pack(s_Pose, bytes);
    g_Client->At(p, bytes, sizeof(bytes));
}

void Follow(Shown& s, const mp::Other& o) {
    const uint64_t now = base::Ticks();
    if (s.news != o.news) {
        const float jump = actors::Squared(o.place.x - s.x, o.place.y - s.y, o.place.z - s.z);
        const bool anew = !s.news || jump > 15 * 15, had = s.posed && !anew;
        s.fromPose = s.pose;
        s.posed = botw::pose::Unpack(o.pose, o.poseSize, s.toPose);
        if (!had) s.fromPose = s.toPose;
        if (anew) { s.x = o.place.x; s.y = o.place.y; s.z = o.place.z; s.turn = o.place.turn; }
        s.fromX = s.x; s.fromY = s.y; s.fromZ = s.z; s.fromTurn = s.turn;
        float t = s.since ? static_cast<float>(now - s.since) : 0;         // how long the last one took to come
        const float least = 0.066f * static_cast<float>(base::kTicksPerSecond), most = 0.25f * static_cast<float>(base::kTicksPerSecond);
        t = t < least ? least : t > most ? most : t;
        s.ticks = s.ticks > 0 ? s.ticks + (t - s.ticks) * 0.2f : t;        // smoothed: one that is late makes nobody slow
        s.since = now;
        s.news = o.news;
        s.to = o.place;
    }
    float k = static_cast<float>(now - s.since) / (s.ticks * actors::kLonger);
    if (k > 1) k = 1;
    s.x = s.fromX + (s.to.x - s.fromX) * k;
    s.y = s.fromY + (s.to.y - s.fromY) * k;
    s.z = s.fromZ + (s.to.z - s.fromZ) * k;
    s.turn = Around(s.fromTurn + Around(s.to.turn - s.fromTurn) * k);
    if (s.posed) botw::pose::Between(s.fromPose, s.toPose, k, s.pose);
}

// The nearest ones of those who are on this map: their places in `others`. Who is shown already stays until someone is clearly nearer.
unsigned Nearest(const mp::Other* others, unsigned count, const botw::Matrix& link, unsigned (&out)[kMostSeen]) {
    char map[32];
    MapHere(map);
    float far[kMostSeen];
    unsigned n = 0;
    for (unsigned i = 0; i < count; ++i) {
        const mp::Other& o = others[i];
        if (!o.placed || !ui::Eq(o.place.map, map)) continue;
        bool shown = false;
        for (const Shown& s : g_Shown) shown = shown || s.number == o.number;
        float d = actors::Of(o.place).Far(actors::Of(link));
        const float limit = shown ? kVanish : kAppear;
        if (d > limit * limit) continue;
        if (shown) d *= 0.7f;
        unsigned at = n < kMostSeen ? n++ : kMostSeen;     // sorted: where it belongs
        if (at == kMostSeen && d >= far[--at]) continue;
        for (; at && far[at - 1] > d; --at) { far[at] = far[at - 1]; out[at] = out[at - 1]; }
        far[at] = d;
        out[at] = i;
    }
    return n;
}

Tag TagOf(const mp::Other& o, float x, float y, float z) {
    Tag t{x, y, z, {}, o.team, o.life, o.most, o.down && (o.tag & mp::kTagFriend)};
    mp::Copy(t.name, o.player);
    return t;
}

void OnFrame() {
    static mp::Other s_Others[mp::kMostOthers];
    botw::Matrix link;
    const bool there = botw::Link(link);
    if (there) { TellWhereLinkIs(link); TellWhatLinkWears(); g_Client->Health(botw::Hearts(), botw::MostHearts()); }
    unsigned nearest[kMostSeen];
    const unsigned here = there ? g_Client->Others(s_Others, mp::kMostOthers) : 0, n = there ? Nearest(s_Others, here, link, nearest) : 0;
    for (Shown& s : g_Shown) s.wanted = false;
    unsigned tags = 0;
    static Tag s_Tags[kMostSeen];
    for (unsigned i = 0; i < n; ++i) {
        const mp::Other& o = s_Others[nearest[i]];
        Shown* s = nullptr;
        for (Shown& a : g_Shown) if (a.number == o.number) s = &a;
        for (Shown& a : g_Shown) if (!s && !a.number && !a.twin.OnItsWay()) s = &a;
        if (!s) continue;                                  // the one it takes the place of is still on its way out
        if (!s->number) { s->number = o.number; s->news = 0; s->since = 0; s->ticks = 0; s->posed = false; base::Log("player %s comes into view", o.player); }
        s->wanted = true;
        s->down = o.down;
        s->isFriend = (o.tag & mp::kTagFriend) != 0;
        Follow(*s, o);
        const botw::Matrix at = botw::Standing(s->x, s->y, s->z, s->turn);
        s->twin.Update();
        if (o.dressed) { botw::Look look; CopyLook(o.look, look); s->twin.Wear(look); }
        if (s->twin.Here()) s->twin.Stand(at, s->posed ? &s->pose : nullptr);
        else if (o.dressed && !s->twin.OnItsWay()) s->twin.Make(at);
        Tag t = TagOf(o, s->x, s->y, s->z);
        if (!(o.tag & mp::kTagName)) { t.name[0] = 0; t.most = 0; }
        if (t.name[0] || t.down) s_Tags[tags++] = t;
    }
    for (Shown& s : g_Shown) {
        if (s.wanted) continue;
        s.twin.Update();                                   // one that was still being made is removed when it is there
        if (s.number && there) { s.twin.Remove(); s.number = 0; }        // not while the game is paused or loading
    }
    if (!there) return;
    Tag far{};
    mp::Place farAt{};
    for (unsigned i = 0; i < here; ++i) {
        const mp::Other& o = s_Others[i];
        if (o.number == g_Followed && o.placed && (o.tag & mp::kTagFind)) { farAt = o.place; far = TagOf(o, farAt.x, farAt.y, farAt.z); }
    }
    mp::Lock l(g_Busy);
    MapHere(g_Me.map);
    g_Me.x = link.X(); g_Me.y = link.Y(); g_Me.z = link.Z();
    g_Far = far;
    g_FarAt = farAt;
    for (unsigned i = 0; i < tags; ++i) g_Tags[i] = s_Tags[i];
    g_TagCount = tags;
    g_TagsAt = base::Ticks();
}

}  // namespace

// In the main field the name is only the area; players see each other across its borders.
void MapHere(char (&out)[32]) {
    ui::Str<32> s;
    s.Add(botw::MapType());
    if (!ui::Eq(s.s, "MainField")) s.Ch('/').Add(botw::MapName());
    for (unsigned i = 0; i < 32; ++i) out[i] = s.s[i];
}

unsigned Near(Seen (&out)[kMostSeen]) {
    unsigned n = 0;
    for (const Shown& s : g_Shown) if (s.number && s.wanted) out[n++] = {s.number, s.x, s.y, s.z, s.down, s.isFriend};
    return n;
}
bool SameMap(const mp::Place& place) { char here[32]; MapHere(here); return ui::Eq(here, place.map); }

void Start(mp::Client& client) { g_Client = &client; botw::StartTwins(); botw::OnFrame(OnFrame); }

// Of the one who is followed: a line at the top, and where they are in the picture, however far away.
static void DrawWay(ui::Canvas& c) {
    Tag t;
    mp::Place at;
    { mp::Lock l(g_Busy); t = g_Far; at = g_FarAt; }
    if (!g_Followed || !at.map[0]) return;
    Way way;
    ui::Str<96> line;
    const bool here = WayTo(at, way);
    line.Add(t.name).Add("   ");
    if (!here) line.Add(way::Place(at.map));
    else if (way.metres < 5) line.Add("right here");
    else { way::Far(line, way.metres); line.Ch(' ').Add(way.where); }
    const float w = c.Width(c.fonts->body, line.s, 24);
    c.Rect(640 - w * 0.5f - 14, 24, w + 28, 34, {0, 0, 0, 0.5f});
    c.Text(c.fonts->body, 640, 27, 24, line.s, TeamColor(t.team), ui::Align::Center);
    float x, y, far;
    if (!here || way.metres < 20 || !botw::InPicture(t.x, t.y + 1, t.z, x, y, far) || x < -1 || x > 1 || y < -1 || y > 1) return;
    c.Diamond(640 + 640 * x, 360 - 360 * y, 9, TeamColor(t.team));
}

void DrawNames(ui::Canvas& c) {
    static Tag s_Tags[kMostSeen];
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
        const float heart = size * 0.42f, below = t.most ? hearts::Height(heart) + 3 : 0;
        const float px = 640 + 640 * x, py = 360 - 360 * y - size - below;
        if (t.down) {                                      // a friend who can be helped: to be seen from afar, with or without a name
            c.Diamond(px, py - 16, 11, kHelp);
            c.Rect(px - 58, py + size + 4, 116, 24, {0, 0, 0, 0.45f});
            c.Text(c.fonts->body, px, py + size + 6, 20, "Needs help", kHelp, ui::Align::Center);
        }
        if (!t.name[0]) continue;
        c.Rect(px - w * 0.5f - 8, py - 2, w + 16, size + 6, {0, 0, 0, 0.45f});
        c.Text(c.fonts->body, px, py, size, t.name, TeamColor(t.team), ui::Align::Center);
        if (t.most && !t.down) hearts::Draw(c, px, py + size + 6, heart, t.life, t.most);
    }
    DrawWay(c);
}

ui::Color TeamColor(uint8_t team) {
    static constexpr ui::Color kTeams[] = {ui::Pal::kText,
                                          {1.00f, 0.45f, 0.40f, 1}, {0.45f, 0.72f, 1.00f, 1}, {0.50f, 0.90f, 0.50f, 1}, {1.00f, 0.85f, 0.35f, 1},
                                           {0.80f, 0.55f, 1.00f, 1}, {1.00f, 0.62f, 0.25f, 1}, {0.40f, 0.92f, 0.88f, 1}, {1.00f, 0.60f, 0.85f, 1}};
    return kTeams[team < sizeof(kTeams) / sizeof(kTeams[0]) ? team : 0];
}

void Follow(uint32_t number) { g_Followed = number; }
uint32_t Followed() { return g_Followed; }

bool WayTo(const mp::Place& to, Way& out) {
    mp::Place me;
    { mp::Lock l(g_Busy); me = g_Me; }
    if (!me.map[0] || !ui::Eq(me.map, to.map)) return false;
    out = {way::Metres(me, to), way::Where(to.x - me.x, to.z - me.z)};
    return true;
}

}  // namespace players
