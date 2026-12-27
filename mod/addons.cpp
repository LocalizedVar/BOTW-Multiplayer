#include "addons.hpp"
#include "base/log.hpp"
#include "base/system.hpp"
#include "botw/items.hpp"
#include "botw/world.hpp"
#include "shared_chests.hpp"
#include "ui/widgets.hpp"

namespace addons {
namespace {

constexpr uint64_t kSecond = base::kTicksPerSecond;
void (*g_Show)(const char*) = nullptr;
std::atomic<uint64_t> g_Seen{0};                           // when Link was there last: not over a menu or while the game loads

std::atomic_flag g_Busy = ATOMIC_FLAG_INIT;                // for all of these
struct Line { char left[64], right[24]; };
struct { char title[64]; Line lines[mp::kMaxBoard]; unsigned count; } g_Board{};
struct { char text[64]; uint64_t until; } g_Countdown{};
char g_Gifts[32][mp::kMaxThing];                           // the first one is next
unsigned g_GiftCount = 0;

bool FirstGift(char (&out)[mp::kMaxThing]) {
    mp::Lock l(g_Busy);
    if (g_GiftCount) mp::Copy(out, g_Gifts[0]);
    return g_GiftCount != 0;
}
void DropGift() {
    mp::Lock l(g_Busy);
    --g_GiftCount;
    for (unsigned i = 0; i < g_GiftCount; ++i) mp::Copy(g_Gifts[i], g_Gifts[i + 1]);
}

void OnFrame() {
    static uint64_t s_Next = 0;
    static int s_Tries = 0;
    char item[mp::kMaxThing];
    botw::Matrix link;
    if (!botw::Link(link)) return;
    const uint64_t now = base::Ticks();
    g_Seen = now;
    if (now < s_Next || !FirstGift(item)) return;
    s_Next = now + kSecond / 2;                            // one after the other: the game shows some things when they are new
    const botw::Gave gave = botw::GiveLink(item);
    if (gave == botw::Gave::Yes) g_Show(ui::Str<160>().Add("You got: ").Add(shared_chests::NameOf(item)).s);
    else if (gave == botw::Gave::NoRoom) {
        if (!s_Tries) g_Show(ui::Str<160>().Add("Make room in your bag to get: ").Add(shared_chests::NameOf(item)).s);
        s_Next = now + 5 * kSecond;
        s_Tries = 1;
        return;
    } else if (++s_Tries < 120) return;                    // it can't be done just now: for a minute
    else g_Show(ui::Str<160>().Add("Your game couldn't take this: ").Add(shared_chests::NameOf(item)).s);
    base::Log("gift %s: %d", item, static_cast<int>(gave));
    s_Tries = 0;
    DropGift();
}

}  // namespace

void Joined() {
    mp::Lock l(g_Busy);
    g_Board = {};
    g_Countdown = {};
}

void Board(const char* title, const mp::BoardLine* lines, unsigned count) {
    mp::Lock l(g_Busy);
    g_Board = {};
    mp::Copy(g_Board.title, title);
    for (; g_Board.count < count && g_Board.count < mp::kMaxBoard; ++g_Board.count) {
        Line& to = g_Board.lines[g_Board.count];
        mp::Copy(to.left, lines[g_Board.count].left);
        mp::Copy(to.right, lines[g_Board.count].right);
    }
}

void Countdown(const char* text, unsigned seconds) {
    mp::Lock l(g_Busy);
    mp::Copy(g_Countdown.text, text);
    g_Countdown.until = seconds ? base::Ticks() + seconds * kSecond : 0;
}

void Give(const char* item) {
    {
        mp::Lock l(g_Busy);
        if (g_GiftCount < 32) { mp::Copy(g_Gifts[g_GiftCount++], item); return; }
    }
    g_Show(ui::Str<160>().Add("Too much is waiting for you already, you don't get: ").Add(shared_chests::NameOf(item)).s);
}

void Draw(ui::Canvas& c) {
    using ui::Align;
    namespace Pal = ui::Pal;
    constexpr float kLeft = 950, kWidth = 300, kRight = kLeft + kWidth, kRow = 27;
    const uint64_t now = base::Ticks();
    if (now - g_Seen > kSecond / 2) return;
    mp::Lock l(g_Busy);
    const ui::Font& f = c.fonts->body;
    float y = 104;                                         // below the rupees
    if (g_Countdown.until > now) {
        const int left = static_cast<int>((g_Countdown.until - now + kSecond - 1) / kSecond), s = left % 60;
        const auto time = ui::Str<16>().Num(left / 60).Ch(':').Ch(static_cast<char>('0' + s / 10)).Ch(static_cast<char>('0' + s % 10));
        c.Rect(kLeft, y, kWidth, 44, {0, 0, 0, 0.55f});
        c.TextFit(f, kLeft + 14, y + 9, 23, 190, g_Countdown.text, Pal::kText);
        c.Text(f, kRight - 14, y + 6, 28, time.s, left <= 10 ? ui::Color{1.00f, 0.35f, 0.30f, 1} : Pal::kGold, Align::Right);
        y += 50;
    }
    if (!g_Board.title[0] && !g_Board.count) return;
    c.Rect(kLeft, y, kWidth, 44 + kRow * static_cast<float>(g_Board.count), {0, 0, 0, 0.55f});
    c.TextFit(f, kLeft + 14, y + 7, 23, kWidth - 28, g_Board.title, Pal::kGold);
    c.Rule(kLeft + 10, y + 36, kWidth - 20, Pal::kLine);
    y += 40;
    for (unsigned i = 0; i < g_Board.count; ++i, y += kRow) {
        const Line& line = g_Board.lines[i];
        const float right = line.right[0] ? c.Width(f, line.right, 21) : 0;
        c.TextFit(f, kLeft + 14, y + 2, 21, kWidth - 40 - (right < 150 ? right : 150), line.left, Pal::kText);
        c.TextFit(f, kRight - 14, y + 2, 21, 150, line.right, Pal::kText, Align::Right);
    }
}

void Start(mp::Client&, void (*show)(const char*)) {
    g_Show = show;
    botw::OnFrame(OnFrame);
}

}  // namespace addons
