#include "join_menu.hpp"

using namespace ui;

namespace {
bool GoodAddress(const char* s) {                          // four numbers with dots
    int parts = 0;
    for (;;) {
        unsigned v = 0, n = 0;
        for (; *s >= '0' && *s <= '9' && n < 4; ++s, ++n) v = v * 10 + static_cast<unsigned>(*s - '0');
        if (!n || v > 255) return false;
        if (++parts == 4) return !*s;
        if (*s++ != '.') return false;
    }
}
void DropSpaces(Str<64>& t) {                              // they can't be seen, and Y types one
    const Str<64> all = t;
    t.Clear();
    for (unsigned i = 0; i < all.n; ++i) if (all.s[i] > ' ') t.Ch(all.s[i]);
}
bool GoodPort(const char* s) {
    unsigned v = 0, n = 0;
    for (; *s >= '0' && *s <= '9' && n < 6; ++s, ++n) v = v * 10 + static_cast<unsigned>(*s - '0');
    return n && !*s && v > 0 && v < 65536;
}
}  // namespace

void JoinMenu::AskPassword(bool known) {
    m_Known = known;
    m_Page = kPassword;
    m_Title.Clear().Add(known ? "Password for " : "New here! Choose a password, ").Add(choice.player.s);
    OpenKeys(m_Title.s, "", 32, false, 1, true);
}

JoinMenu::Wish JoinMenu::Form(const Pad& p, bool busy) {
    MoveCursor(p, m_Row, m_Top, kRows);
    if (!p.a && !p.plus) return Wish::None;
    const int row = p.plus ? kJoin : m_Row;
    if (row <= kName) {
        const char* titles[] = {"Server address", "Port", "Your name on servers"};
        const Str<64>* values[] = {&choice.address, &choice.port, &choice.player};
        const unsigned most[] = {15, 5, mp::kMaxName};
        // "This PC" isn't kept in the field: a new address would be typed behind it.
        const bool afresh = row == kServer && Eq(choice.address.s, "127.0.0.1");
        OpenKeys(titles[row], afresh ? "" : values[row]->s, most[row], false, row == kName ? 1 : 0);
        m_Page = kField;
        return Wish::None;
    }
    if (row == kAlone) return Wish::Alone;
    if (busy) { Note("Still hanging up, one moment"); return Wish::None; }
    m_Why.Clear();
    DropSpaces(choice.address);
    DropSpaces(choice.port);
    if (!GoodAddress(choice.address.s)) {
        m_Why.Clear().Add("\"").Add(choice.address.s).Add("\" is no IP address. It is four numbers up to 255 with dots, such as 192.168.0.10");
        Note("Please correct the address", true);
        return Wish::None;
    }
    if (!GoodPort(choice.port.s)) { Note("The port is a number from 1 to 65535", true); return Wish::None; }
    if (!mp::GoodName(choice.player.s)) { Note("Names: letters, digits, _ and -", true); return Wish::None; }
    m_Page = kWaiting;
    m_Waited = 0;
    m_Why.Clear();
    return Wish::Join;
}

JoinMenu::Wish JoinMenu::Tick(const Pad& held, mp::State state, bool busy, bool loading, bool known, const char* why) {
    NextFrame();
    Pad p = Edges(held, m_Page != kForm && m_Page != kWaiting);
    m_Loading = loading;
    switch (m_Page) {
        case kForm:
            if (m_AtOnce) { m_AtOnce = false; p = {}; p.plus = true; }
            return Form(p, busy);
        case kField: {
            const KeyResult r = TickKeys(p);
            if (r == KeyResult::Typing) return Wish::None;
            if (r == KeyResult::Done && m_Field.n) (m_Row == kServer ? choice.address : m_Row == kPort ? choice.port : choice.player) = m_Field;
            m_Page = kForm;
            return Wish::None;
        }
        case kWaiting:
            ++m_Waited;
            m_Unreachable = state == mp::State::Offline || (m_Unreachable && state == mp::State::Connecting);
            if (state == mp::State::Refused) { m_Why.Clear().Add(why); m_Page = kForm; Note("Not joined", true); return Wish::None; }
            if (state == mp::State::NeedsPassword) { m_Why.Clear().Add(why); AskPassword(known); return Wish::None; }
            if (p.b) { m_Page = kForm; m_Why.Clear(); return Wish::Cancel; }
            return Wish::None;
        case kPassword: case kAgain: {
            const KeyResult r = TickKeys(p);
            if (r == KeyResult::Typing) return Wish::None;
            if (r == KeyResult::Cancel) { m_Page = kForm; m_Why.Clear(); return Wish::Cancel; }
            if (!m_Field.n) return Wish::None;
            if (m_Page == kPassword) {
                m_Password = m_Field;
                if (!m_Known) { m_Page = kAgain; OpenKeys("The same password once more", "", 32, false, 1, true); return Wish::None; }
            } else if (!Eq(m_Password.s, m_Field.s)) {
                m_Why.Clear().Add("These were two different ones. Please choose again.");
                AskPassword(false);
                return Wish::None;
            }
            m_Page = kWaiting;
            m_Waited = 0;
            m_Why.Clear();
            return Wish::Password;
        }
    }
    return Wish::None;
}

void JoinMenu::Draw(Canvas& c) {
    const Font& f = c.fonts->body;
    c.RectV(0, 0, 1280, 720, {0.03f, 0.06f, 0.08f, 0.97f}, {0.01f, 0.02f, 0.03f, 0.97f});
    c.Text(c.fonts->title, 640, 60, 62, "Multiplayer", Pal::kText, Align::Center);
    c.Rule(240, 134, 800, Pal::kLine);
    c.Diamond(640, 135, 6, Pal::kGold);
    const char* labels[] = {"Server address", "Port", "Name", "Join", "Play alone"};
    const char* values[] = {choice.address.s, choice.port.s, choice.player.s, "", ""};
    Panel(c, 310, 190, 660, 330);
    for (int i = 0; i < kRows; ++i) {
        const float y = 214 + 52 * static_cast<float>(i) + (i >= kJoin ? 20.0f : 0.0f);
        const bool on = i == m_Row && m_Page == kForm;
        Row(c, 340, y, 600, on, true);
        const Color col = on ? Pal::kSelect : Pal::kText;
        if (i >= kJoin) c.Text(f, 640, y + 6, 28, labels[i], col, Align::Center);
        else { c.Text(f, 360, y + 6, 28, labels[i], col); c.Text(f, 920, y + 6, 28, values[i], Pal::kGold, Align::Right); }
    }
    if (m_Why.n && m_Page == kForm) c.TextFit(f, 640, 545, 26, 900, m_Why.s, Pal::kWarn, Align::Center);
    else c.Text(f, 640, 548, 22, "Everyone has their own progress. Other players appear in your world.", Pal::kDim, Align::Center);
    const H form[] = {{Icon::A, "Choose"}, {Icon::Plus, "Join"}};
    Footer(c, form, 2);
    if (m_Page == kWaiting) {
        Box(c, 340, 250, 600, 200);
        const char* what = m_Loading ? "Getting your save from the server..." : m_Unreachable ? "The server doesn't answer. Trying again..." : "Joining...";
        c.TextFit(f, 640, 300, 30, 540, what, Pal::kText, Align::Center);
        const float w = 200, t = static_cast<float>(m_Waited % 60) / 60.0f;
        c.Rule(640 - w + 2 * w * t - 40, 356, 80, Pal::kGold, 2);
        c.Hint(640 - c.HintWidth(Icon::B, "Cancel") * 0.5f, 390, Icon::B, "Cancel", Pal::kDim);
    } else if (m_Page != kForm) {
        DrawKeys(c);
        if (m_Why.n) c.TextFit(f, 640, 617, 26, 900, m_Why.s, Pal::kWarn, Align::Center);
        else if (m_Page != kField && !m_Known) c.TextFit(f, 640, 619, 22, 1000, "Use one that you use nowhere else.", Pal::kDim, Align::Center);
    }
}
