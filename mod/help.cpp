#include "help.hpp"
#include "actors.hpp"
#include "base/log.hpp"
#include "base/pad.hpp"
#include "base/system.hpp"
#include "botw/link.hpp"
#include "botw/world.hpp"
#include "lying.hpp"
#include "players.hpp"
#include "shared_world.hpp"
#include "ui/widgets.hpp"
#include "way.hpp"

namespace help {
namespace {

using base::pad::Button;
constexpr float kFriendNear = 80, kReach = 2.5f;           // metres: who could come in time; who is next to him
constexpr int kBack = 12;                                  // quarters of a heart he gets up with
constexpr uint64_t kBlowMs = 1000;                         // from a blow to its end

mp::Client* g_Client = nullptr;
void (*g_Show)(const char*) = nullptr;

// Between the game's thread and the one that works out what a blow does.
std::atomic<bool> g_Friends{false}, g_Down{false}, g_Dies{false};
std::atomic<uint64_t> g_HurtAt{0};
std::atomic<uint32_t> g_HurtBy{0}, g_HelpedBy{0};
// For the picture.
std::atomic<uint32_t> g_Left{0}, g_Helps{0};
std::atomic<float> g_Done{0};

Lying g_Lying;
Helping g_Helping;

uint64_t Now() { return base::Ticks() / (base::kTicksPerSecond / 1000); }

bool MayDie() {
    if (g_Dies) return true;
    if (g_Down) return false;
    if (!g_Friends || Now() - g_HurtAt < kBlowMs) return true;
    g_Down = true;
    return false;
}

void Reset() {
    g_Down = g_Dies = false;
    g_HelpedBy = 0;
    g_Lying = {};
    g_Client->Down(false);
}

void Crouch() {
#if MOD_DEV
    static char s_Does[48] = {};
    if (const char* does = botw::AnimationOf(botw::LinkActor()); !ui::Eq(does, s_Does)) { mp::Copy(s_Does, does); base::Log("lies there: %s", s_Does); }
#endif
    static uint64_t s_Pressed = 0;
    if (Now() - s_Pressed < 1500 || ui::StartsWith(botw::AnimationOf(botw::LinkActor()), "Squat")) return;
    s_Pressed = Now();
    base::pad::Press(Mask(Button::StickL), 3);
}

void Lie(bool friends) {
    static uint64_t s_Tried = 0;
    const uint64_t now = Now();
    if (const uint32_t by = g_HelpedBy) {
        botw::SetHearts(kBack);
        char name[mp::kMaxName + 1];
        if (g_Client->NameOf(by, name)) g_Show(ui::Str<64>().Add(name).Add(" has helped you up").s);
        base::Log("helped up by player %u", by);
        return Reset();
    }
    if (!g_Lying.Began()) base::Log("the last heart is gone, but a friend is near");
    switch (g_Lying.Frame(now, friends, (shared_world::Rules() & mp::kHelpUp) != 0, base::pad::Held(Button::B))) {
        case Lying::Then::Up: base::Log("up again: the server is away"); return Reset();
        case Lying::Then::Dies:
            g_Dies = true;
            if (now - s_Tried < 1000) return;              // a blow does nothing right after another one
            s_Tried = now;
            botw::HurtLink(400, false);
            return;
        case Lying::Then::Waits: break;
    }
    g_Client->Down(true);
    g_Left = g_Lying.Left(now);
    base::pad::HideAll(4);
    Crouch();
}

void HelpOthers(const botw::Matrix& link, const players::Seen* seen, unsigned n) {
    static uint32_t s_Told[players::kMostSeen] = {};
    uint32_t reach = 0;
    float nearest = kReach * kReach;
    for (unsigned i = 0; i < n; ++i) {
        const players::Seen& s = seen[i];
        if (!s.down || !s.isFriend) continue;
        const float x = s.x - link.X(), y = s.y - link.Y(), z = s.z - link.Z(), far = actors::Squared(x, y, z);
        if (far < nearest) { nearest = far; reach = s.number; }
        bool told = false;
        for (const uint32_t t : s_Told) told = told || t == s.number;
        char name[mp::kMaxName + 1];
        if (told || !g_Client->NameOf(s.number, name)) continue;
        for (uint32_t& t : s_Told) if (!t) { t = s.number; break; }
        ui::Str<128> line;
        line.Add(name).Add(" is down, ");
        way::Far(line, __builtin_sqrtf(far));
        g_Show(line.Ch(' ').Add(way::Where(x, z)).Add(". Stand next to them to help").s);
    }
    for (uint32_t& t : s_Told) {
        bool still = false;
        for (unsigned i = 0; i < n; ++i) still = still || (seen[i].number == t && seen[i].down);
        if (!still) t = 0;
    }
    if (g_Helping.Frame(Now(), reach)) g_Client->HelpUp(reach);
    g_Done = g_Helping.Done(Now());
    g_Helps = reach;
}

void OnFrame() {
    static uint64_t s_Away = 0;
    static bool s_Beaten = false;
    botw::Matrix link;
    if (!botw::Link(link)) {
        g_Friends = false;
        g_Helps = 0;
        if (!s_Away) s_Away = Now();
        if (g_Down && Now() - s_Away > 2000) Reset();      // another save is loaded, for example
        return;
    }
    s_Away = 0;
    if (botw::Hearts() <= 0) {
        if (!s_Beaten) g_Client->Beaten(Now() - g_HurtAt < 5000 ? g_HurtBy.load() : 0);
        s_Beaten = true;
        if (g_Down) Reset();
        return;
    }
    s_Beaten = false;
    players::Seen seen[players::kMostSeen];
    const unsigned n = players::Near(seen);
    bool friends = false;
    for (unsigned i = 0; i < n; ++i)
        friends = friends || (seen[i].isFriend && !seen[i].down &&
                              actors::Squared(seen[i].x - link.X(), seen[i].y - link.Y(), seen[i].z - link.Z()) < kFriendNear * kFriendNear);
    g_Friends = friends && (shared_world::Rules() & mp::kHelpUp);
    if (g_Down) { g_Helps = 0; return Lie(friends); }
    HelpOthers(link, seen, n);
}

void Bar(ui::Canvas& c, float y, float done, ui::Color color) {
    c.Rect(490, y, 300, 10, {0, 0, 0, 0.6f});
    c.Rect(492, y + 2, 296 * done, 6, color);
}

}  // namespace

void HurtBy(uint32_t player) { g_HurtBy = player; g_HurtAt = Now(); }
void HelpedUp(uint32_t who) { if (g_Down) g_HelpedBy = who; }

void Draw(ui::Canvas& c) {
    namespace Pal = ui::Pal;
    if (g_Down && !g_Dies) {
        const uint32_t left = g_Left;
        c.RectV(0, 440, 1280, 280, {0.12f, 0, 0, 0}, {0.12f, 0, 0, 0.85f});
        c.Text(c.fonts->title, 640, 540, 46, "You are down", Pal::kText, ui::Align::Center);
        const auto how = ui::Str<64>().Add("A friend can help you up: ").Num((left + 999) / 1000).Add(" s");
        c.Text(c.fonts->body, 640, 598, 25, how.s, Pal::kText, ui::Align::Center);
        Bar(c, 636, static_cast<float>(left) / Lying::kMost, {0.93f, 0.16f, 0.20f, 1});
        c.Hint(640 - c.HintWidth(ui::Icon::B, "Hold to give up") * 0.5f, 656, ui::Icon::B, "Hold to give up", Pal::kDim);
        return;
    }
    char name[mp::kMaxName + 1];
    if (!g_Helps || !g_Client->NameOf(g_Helps, name)) return;
    c.Rect(480, 566, 320, 62, {0, 0, 0, 0.5f});
    c.TextFit(c.fonts->body, 640, 572, 25, 300, ui::Str<64>().Add("Helping ").Add(name).Add(" up").s, Pal::kText, ui::Align::Center);
    Bar(c, 608, g_Done, Pal::kGold);
}

void Start(mp::Client& client, void (*show)(const char*)) {
    g_Client = &client;
    g_Show = show;
    botw::AskBeforeDying(MayDie);
    botw::OnFrame(OnFrame);
}

}  // namespace help
