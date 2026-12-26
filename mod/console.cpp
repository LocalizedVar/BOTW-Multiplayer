#include "console.hpp"
#include "base/files.hpp"
#include "base/log.hpp"
#include "base/pad.hpp"
#include "comfort.hpp"
#include "ui/game_font.hpp"

using namespace ui;

namespace {
constexpr const char* kFile = "sd:/BOTW Multiplayer/settings.txt";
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
    for (size_t i = 0; i < size; ++i) {                    // key=digit
        Str<32> key;
        for (; i < size && text[i] != '=' && text[i] != '\n'; ++i) if (text[i] > ' ') key.Ch(text[i]);
        if (i + 1 >= size || text[i] != '=') continue;
        const int v = text[i + 1] - '0';
        for (int r = 0; r < kRows; ++r) if (Eq(key.s, kKeysInFile[r]) && v >= 0 && v <= Most(r)) Set(r, v);
        while (i < size && text[i] != '\n') ++i;
    }
    base::Log("console: skip cutscenes %d, instant text %d, text goes on %d", Get(0), Get(1), Get(2));
}

void Console::Save() {
    Str<256> t;
    for (int r = 0; r < kRows; ++r) t.Add(kKeysInFile[r]).Ch('=').Num(Get(r)).Ch('\n');
    base::MakeFolder("sd:/BOTW Multiplayer");
    if (!base::WriteWhole(kFile, t.s, t.n)) Note("This couldn't be saved", true);
}

void Console::Change(int by) {
    const int n = Most(m_Row) + 1;
    Set(m_Row, (Get(m_Row) + by + n) % n);
    Save();
}

void Console::Tick(Canvas& c, mp::Client& client, uint8_t rules) {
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
    MoveCursor(p, m_Row, m_Top, kRows);
    if (p.a || p.right) Change(1);
    else if (p.left) Change(-1);
    if (p.b || p.plus || p.minus) { m_Open = false; return; }
    Draw(c, client, rules);
}

void Console::Draw(Canvas& c, mp::Client& client, uint8_t rules) {
    const Font& f = c.fonts->body;
    c.RectV(0, 0, 1280, 720, {0.03f, 0.06f, 0.08f, 0.86f}, {0.01f, 0.02f, 0.03f, 0.90f});
    c.Text(c.fonts->title, 640, 30, 54, "Console", Pal::kText, Align::Center);
    c.Rule(240, 98, 800, Pal::kLine);
    c.Diamond(640, 99, 6, Pal::kGold);

    Panel(c, 90, 130, 680, 250);
    c.Text(f, 116, 144, 22, "Yours, on this console only", Pal::kDim);
    for (int r = 0; r < kRows; ++r) {
        const float y = 186 + 58 * static_cast<float>(r);
        const bool on = r == m_Row;
        Row(c, 116, y, 628, on, true);
        const int v = Get(r);
        c.Text(f, 134, y + 6, 27, kNames[r], on ? Pal::kSelect : Pal::kText);
        c.Text(f, 726, y + 6, 27, v == 0 ? "Off" : v == 1 ? "On" : "All", v ? Pal::kGold : Pal::kOff, Align::Right);
    }
    c.TextFit(f, 430, 394, 21, 680, kAbout[m_Row], Pal::kDim, Align::Center);

    const bool in = client.Now() == mp::State::Online;
    Panel(c, 90, 440, 680, 184);
    c.Text(f, 116, 454, 22, "The server's, in its server.cfg", Pal::kDim);
    const struct { const char* name; bool on; } theirs[] = {{"Players can hurt each other", (rules & mp::kPvP) != 0},
        {"Flurry rush and slow time near other players", !(rules & mp::kPvP) || (rules & mp::kPvPSlowTime)}, {"Items, enemies and boxes are shared", (rules & mp::kSharedWorld) != 0}};
    float y = 492;
    for (const auto& t : theirs) {
        c.TextFit(f, 134, y, 25, 500, t.name, in ? Pal::kText : Pal::kOff);
        c.Text(f, 726, y, 25, !in ? "-" : t.on ? "On" : "Off", in && t.on ? Pal::kGold : Pal::kOff, Align::Right);
        y += 40;
    }

    Panel(c, 810, 130, 380, 494);
    Str<64> title;
    if (in) title.Add("Here with you, ").Num(client.RoundTripMs()).Add(" ms");
    else title.Add("Not connected");
    c.Text(f, 836, 144, 22, title.s, Pal::kDim);
    static mp::Other s_Others[mp::kMostOthers];
    const unsigned n = in ? client.Others(s_Others, mp::kMostOthers) : 0;
    y = 186;
    for (unsigned i = 0; i < n && i < 11; ++i, y += 38) {
        c.Text(f, 836, y, 26, s_Others[i].player, Pal::kText);
        if (s_Others[i].placed) c.TextFit(f, 1166, y + 3, 20, 170, s_Others[i].place.map, Pal::kDim, Align::Right);
    }
    if (in && !n) c.Text(f, 836, y, 24, "Nobody else yet", Pal::kOff);
    const H h[] = {{Icon::A, "Change"}, {Icon::B, "Close"}};
    Footer(c, h, 2);
}
