#include "console.hpp"
#include "base/files.hpp"
#include "base/log.hpp"
#include "base/pad.hpp"
#include "comfort.hpp"
#include "enemies.hpp"
#include "folder.hpp"
#include "players.hpp"
#include "ui/game_font.hpp"
#include "way.hpp"

using namespace ui;

namespace {
constexpr const char* kFile = MOD_FOLDER "/settings.txt";
constexpr int kRows = 3;
constexpr const char* kNames[kRows] = {"Skip cutscenes", "Instant text", "Text goes on by itself"};
constexpr const char* kKeysInFile[kRows] = {"skip_cutscenes", "instant_text", "text_goes_on"};
constexpr const char* kAbout[kRows] = {
    "Cutscenes are skipped as soon as the game allows it. \"All\" also skips the three it never does; that is less tested.",
    "What people say is there at once instead of letter by letter.",
    "Pages with nothing to choose are turned without pressing A."};
int Most(int row) { return row ? 1 : comfort::kSkipAll; }
int Get(int row) { return row == 0 ? comfort::g_Skip.load() : row == 1 ? comfort::g_InstantText.load() : comfort::g_TextGoesOn.load(); }
void Set(int row, int v) {
    if (row == 0) comfort::g_Skip = static_cast<uint8_t>(v);
    else (row == 1 ? comfort::g_InstantText : comfort::g_TextGoesOn) = v != 0;
}
}  // namespace

void Console::Load() {
    char text[512];
    size_t size = 0;
    if (!base::ReadWhole(kFile, text, sizeof(text), size)) return;
    mp::EachSetting(text, size, [](const char* key, const char* value) {
        const int v = value[0] - '0';
        for (int r = 0; r < kRows; ++r) if (Eq(key, kKeysInFile[r]) && v >= 0 && v <= Most(r)) Set(r, v);
    });
    base::Log("console: skip cutscenes %d, instant text %d, text goes on %d", Get(0), Get(1), Get(2));
}

void Console::Save() {
    Str<256> t;
    for (int r = 0; r < kRows; ++r) t.Add(kKeysInFile[r]).Ch('=').Num(Get(r)).Ch('\n');
    base::MakeFolder(MOD_FOLDER);
    if (!base::WriteWhole(kFile, t.s, t.n)) Note("This couldn't be saved", true);
}

void Console::Change(int by) {
    const int n = Most(m_Row) + 1;
    Set(m_Row, (Get(m_Row) + by + n) % n);
    Save();
}

void Console::Tick(Canvas& c, mp::Client& client, uint16_t rules) {
    using base::pad::Button;
    const bool both = base::pad::Held(Button::Down) && base::pad::Held(Button::A), pressed = both && !m_Held;
    m_Held = both;
    if (!m_Open) {
        if (!pressed) return;
        m_Open = true;
        ResetInput();
    }
    base::pad::HideAll(16);                                // a little longer than it is open: what closes it isn't for the game
    NextFrame();
    const Pad p = Edges(ReadPad(), false);
    m_Count = client.Others(m_Others, mp::kMostOthers);
    if (p.l || p.r) m_OnPlayers = p.r;
    if (m_OnPlayers) Players(p, client);
    else {
        MoveCursor(p, m_Row, m_Top, kRows);
        if (p.a || p.right) Change(1);
        else if (p.left) Change(-1);
    }
    if (p.b || p.plus || p.minus) m_Open = false;
    if (!m_Open) return;
    Draw(c, client, rules);
}

void Console::Players(const Pad& p, mp::Client& client) {
    MoveCursor(p, m_Player, m_PlayerTop, static_cast<int>(m_Count));
    if (m_PlayerTop > m_Player || !m_Count) m_PlayerTop = m_Player;
    if (!m_Count) return;
    const mp::Other& o = m_Others[m_Player];
    if (p.x && (o.tag & mp::kTagFind)) players::Follow(o.number == players::Followed() ? 0 : o.number);
    if (p.a && (o.tag & mp::kTagWarp)) {
        client.WarpTo(o.number);
        m_Open = false;                                    // what comes of it is seen in the game, or said in a line
    }
}

void Console::Draw(Canvas& c, mp::Client& client, uint16_t rules) {
    const Font& f = c.fonts->body;
    c.RectV(0, 0, 1280, 720, {0.03f, 0.06f, 0.08f, 0.86f}, {0.01f, 0.02f, 0.03f, 0.90f});
    c.Text(c.fonts->title, 640, 30, 54, "Console", Pal::kText, Align::Center);
    c.Rule(240, 98, 800, Pal::kLine);
    c.Diamond(640, 99, 6, Pal::kGold);

    Panel(c, 90, 130, 680, 208);
    c.Text(f, 116, 142, 22, "Yours, on this console only", Pal::kDim);
    for (int r = 0; r < kRows; ++r) {
        const float y = 176 + 50 * static_cast<float>(r);
        const bool on = r == m_Row && !m_OnPlayers;
        Row(c, 116, y, 628, on, true);
        const int v = Get(r);
        c.Text(f, 134, y + 6, 27, kNames[r], on ? Pal::kSelect : Pal::kText);
        c.Text(f, 726, y + 6, 27, v == 0 ? "Off" : v == 1 ? "On" : "All", v ? Pal::kGold : Pal::kOff, Align::Right);
    }
    c.TextFit(f, 430, 346, 21, 680, kAbout[m_Row], Pal::kDim, Align::Center);

    const bool in = client.Now() == mp::State::Online;
    Panel(c, 90, 384, 680, 240);
    c.Text(f, 116, 394, 22, "The server's, in its server.cfg", Pal::kDim);
    const struct { const char* name; bool on;
    } theirs[] = {{"Players can hurt each other", (rules & mp::kPvP) != 0},
                  {"Flurry rush and slow time near other players", !(rules & mp::kPvP) || (rules & mp::kPvPSlowTime)},
                  {"Items, enemies and boxes are shared", (rules & mp::kSharedWorld) != 0},
                  {"The same time of day for all", (rules & mp::kSharedTime) != 0},
                  {"A blood moon is one for all", (rules & mp::kSharedMoon) != 0},
                  {"The same weather for all in one region", (rules & mp::kSharedWeather) != 0},
                  {"Friends can help each other up", (rules & mp::kHelpUp) != 0},
                  {"Shrines and towers are found for all", (rules & mp::kSharedDiscoveries) != 0}};
    float y = 424;
    for (const auto& t : theirs) {
        c.TextFit(f, 134, y, 19, 500, t.name, in ? Pal::kText : Pal::kOff);
        c.Text(f, 726, y, 19, !in ? "-" : t.on ? "On" : "Off", in && t.on ? Pal::kGold : Pal::kOff, Align::Right);
        y += 21;
    }
    const unsigned tougher = rules & mp::kSharedWorld ? enemies::g_Tougher.load() : 0;
    c.TextFit(f, 134, y, 19, 500, "Enemies are tougher for each further player", in ? Pal::kText : Pal::kOff);
    const auto percent = Str<16>().Ch('+').Num(static_cast<int>(tougher)).Ch('%');
    c.Text(f, 726, y, 19, !in ? "-" : tougher ? percent.s : "Off", in && tougher ? Pal::kGold : Pal::kOff, Align::Right);

    DrawPlayers(c, client);
    if (m_OnPlayers) {
        const bool any = m_Count != 0;
        const uint8_t tag = any ? m_Others[m_Player].tag : 0;
        H h[5];
        int n = 0;
        if (tag & mp::kTagWarp) h[n++] = {Icon::A, "Go there"};
        if (tag & mp::kTagFind) h[n++] = {Icon::X, m_Others[m_Player].number == players::Followed() ? "Stop showing the way" : "Show the way"};
        h[n++] = {Icon::L, "Settings"};
        h[n++] = {Icon::B, "Close"};
        return Footer(c, h, n);
    }
    const H h[] = {{Icon::A, "Change"}, {Icon::R, "Players"}, {Icon::B, "Close"}};
    Footer(c, h, 3);
}

void Console::DrawPlayers(Canvas& c, mp::Client& client) {
    const Font& f = c.fonts->body;
    const bool in = client.Now() == mp::State::Online;
    Panel(c, 790, 130, 420, 494);
    Str<64> title;
    if (in) title.Add("Here with you, ").Num(client.RoundTripMs()).Add(" ms");
    else title.Add("Not connected");
    c.Text(f, 812, 144, 22, title.s, Pal::kDim);
    if (in && !m_Count) c.Text(f, 812, 186, 24, "Nobody else yet", Pal::kOff);
    for (int i = m_PlayerTop; i < static_cast<int>(m_Count) && i < m_PlayerTop + kVisible; ++i) {
        const mp::Other& o = m_Others[i];
        const float y = 184 + 47 * static_cast<float>(i - m_PlayerTop);
        const bool on = m_OnPlayers && i == m_Player;
        Row(c, 806, y, 388, on, true);
        if (o.number == players::Followed()) c.Diamond(818, y + 21, 5, Pal::kGold);
        c.TextFit(f, 830, y + 7, 25, 190, o.player, o.team ? players::TeamColor(o.team) : on ? Pal::kSelect : Pal::kText);
        if (!o.placed || !(o.tag & mp::kTagFind)) continue;
        Str<48> where;
        players::Way way;
        if (players::WayTo(o.place, way)) { way::Far(where, way.metres); where.Ch(' ').Add(way.where); } else where.Add(way::Place(o.place.map));
        c.TextFit(f, 1184, y + 10, 20, 165, where.s, Pal::kDim, Align::Right);
    }
    const int left = static_cast<int>(m_Count) - m_PlayerTop - kVisible;
    if (left > 0) c.Text(f, 1184, 144, 20, Str<32>().Add("and ").Num(left).Add(" more below").s, Pal::kDim, Align::Right);
}
