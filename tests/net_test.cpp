// The real client against the real server, on this PC. Every part uses a port of its own.
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "../mod/climates.hpp"
#include "../mod/clock_right.hpp"
#include "../mod/lying.hpp"
#include "../mod/moon.hpp"
#include "../mod/news.hpp"
#include "../shared/sockets.hpp"
#include "../client/client.hpp"
#include "../server/config.hpp"
#include "../server/plugins.hpp"
#include "../server/server.hpp"
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <vector>
#undef near    // of the Windows headers
#undef far

#ifdef _WIN32
extern "C" __declspec(dllimport) unsigned long __stdcall GetCurrentProcessId();
static const char *const kWelcome = "Welcome.dll", *const kBroken = "Broken.dll", *const kHide = "HideAndSeek.dll",
                  *const kHunt = "Hunt.dll", *const kCommands = "Commands.dll",
                  *const kCantLoad = "plugin Broken: Windows can't load it";
#else
#include <unistd.h>
static int GetCurrentProcessId() { return getpid(); }
template <size_t N>
static void strcpy_s(char (&to)[N], const char* from) {
    snprintf(to, N, "%s", from);
}
#define sprintf_s snprintf
static const char *const kWelcome = "Welcome.so", *const kBroken = "Broken.so", *const kHide = "HideAndSeek.so",
                  *const kHunt = "Hunt.so", *const kCommands = "Commands.so",
                  *const kCantLoad = "plugin Broken: Linux can't load it";
#endif
using namespace mp;
namespace net = mp::network;

static int g_Fails = 0;
static const std::atomic<bool> g_Never{false};
static void Check(bool ok, const char* what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_Fails;
}

struct Running {    // a server on its own thread
    std::unique_ptr<Server> server;
    std::atomic<bool> stop{false};
    std::atomic<size_t> players{0};
    std::mutex lock;
    std::string log;
    std::thread thread;
    std::unique_ptr<Plugins> plugins;
    static ServerSetup Usual(uint16_t port, unsigned helloMs, unsigned silenceMs, size_t most) {
        ServerSetup s;
        s.port = port;
        s.helloMs = helloMs;
        s.silenceMs = silenceMs;
        s.mostPlayers = most;
        return s;
    }
    explicit Running(uint16_t port = 0, unsigned helloMs = 10000, unsigned silenceMs = 30000, size_t most = 64)
        : Running(Usual(port, helloMs, silenceMs, most)) {}
    explicit Running(ServerSetup s, const std::filesystem::path& folder = {}, Events* events = nullptr) {
        s.say = [this](const std::string& l) {
            std::lock_guard g(lock);
            log += l + "\n";
        };
        server = std::make_unique<Server>(s);
        std::string why;
        if (!server->Start(why)) {
            printf("FAIL  server: %s\n", why.c_str());
            ++g_Fails;
        }
        if (!folder.empty()) {
            plugins = std::make_unique<Plugins>(*server, folder, s.say);
            plugins->Load();
        }
        if (events) server->Listen(events);
        thread = std::thread([this] {
            while (!stop) {
                server->Step(20);
                if (plugins) plugins->Tick(20);
                players = server->Players();
            }
        });
    }
    ~Running() {
        stop = true;
        thread.join();
        plugins.reset();
    }
    bool Said(const char* what) {
        std::lock_guard g(lock);
        return log.find(what) != std::string::npos;
    }
};

struct Playing final : WorldEvents {    // a client on its own thread
    static inline thread_local Playing* s_Me = nullptr;
    Client client;
    std::mutex lock;
    std::string shown, addon, chests;
    bool Got(const char* what) {
        std::lock_guard g(lock);
        return chests.find(what) != std::string::npos;
    }
    std::thread thread;
    bool Shown(const char* what) {
        std::lock_guard g(lock);
        return shown.find(what) != std::string::npos;
    }
    Playing(uint16_t port, const char* name, const char* password = "", SaveStore* saves = nullptr, unsigned silenceMs = 600) {
        client.setup.saves = saves;
        client.GivePassword(password);
        client.setup.show = [](const char* t) {
            std::lock_guard g(s_Me->lock);
            s_Me->shown += std::string(t) + "\n";
        };
        client.setup.addon = [](const char* c, const uint8_t* d, size_t n) {
            std::lock_guard g(s_Me->lock);
            s_Me->addon += c + std::string(":") + std::string(reinterpret_cast<const char*>(d), n);
        };
        client.setup.opened = [](const char* c, const char* i, const char* who) {
            std::lock_guard g(s_Me->lock);
            s_Me->chests += std::string(c) + "=" + i + "/" + who + ";";
        };
        client.setup.world = this;
        client.setup.port = port;
        strcpy_s(client.setup.project, "Test 1");
        strcpy_s(client.setup.player, name);
        client.setup.pingMs = 50;
        client.setup.firstRetryMs = 50;
        client.setup.lastRetryMs = 200;
        client.setup.silenceMs = silenceMs;
        client.setup.saveAgainMs = 100;
        thread = std::thread([this] {
            s_Me = this;
            client.Run();
        });
    }
    ~Playing() {
        client.Stop();
        thread.join();
    }

    std::string world;    // what others did, one after the other
    bool Heard(const char* what) {
        std::lock_guard g(lock);
        return world.find(what) != std::string::npos;
    }
    int Times(const char* what) {
        std::lock_guard g(lock);
        int n = 0;
        for (size_t at = 0; (at = world.find(what, at)) != std::string::npos; ++at) ++n;
        return n;
    }
    template <class... A>
    void Note(const char* format, A... a) {
        char t[200];
        snprintf(t, sizeof(t), format, a...);
        std::lock_guard g(lock);
        world += t;
    }
    void Rules(uint16_t r, bool same) override { Note("rules %d %s;", r, same ? "same" : "new"); }
    void Claimed(const char* chest, bool ours) override { Note("claim %s %d;", chest, ours); }
    void Gone(const char* thing, uint32_t who) override { Note("gone %s %u;", thing, who); }
    void Mobs(uint32_t whose, const Mob* m, unsigned n) override {
        for (unsigned i = 0; i < n; ++i) Note("mob %u of %u at %.0f life %d %s;", m[i].number, whose, m[i].x, m[i].life, m[i].does);
    }
    void Hit(uint32_t who, uint32_t mob, uint16_t lost) override { Note("hit %u by %u -%d;", mob, who, lost); }
    void Struck(uint32_t who, uint16_t quarters, bool down) override { Note("struck by %u -%d %d;", who, quarters, down); }
    void Dropped(uint32_t number, uint32_t who, uint32_t theirs, const Thing& t) override {
        Note("drop %u of %u/%u %s %.0f %u;", number, who, theirs, t.name, t.at.x, t.life);
        if (t.power) Note("power %u %u;", t.power, t.powerBy);
    }
    void Taken(uint32_t number, uint32_t who) override { Note("taken %u by %u;", number, who); }
    std::atomic<float> hour{-1};
    void Tougher(uint16_t percent) override { Note("tougher %d;", percent); }
    void RulesNow(uint16_t r) override { Note("now %d;", r); }
    void Time(float h, bool passed) override {
        hour = h;
        Note("time %d %d;", static_cast<int>(h), passed);
    }
    void Weather(uint8_t climate, uint8_t weather) override { Note("weather %d %d;", climate, weather); }
    void Moon(bool tonight) override { Note("moon %d;", tonight); }
    void Warp(const Place& to) override { Note("warp %s %.0f;", to.map, to.x); }
    void HelpedUp(uint32_t who) override { Note("helped by %u;", who); }
    void Board(const char* title, const BoardLine* lines, unsigned count) override {
        std::string all;
        for (unsigned i = 0; i < count; ++i) all += std::string("|") + lines[i].left + "=" + lines[i].right;
        Note("board %s%.150s;", title, all.c_str());
    }
    void Countdown(const char* text, uint16_t seconds) override { Note("count %.20s %d;", text, seconds); }
    void Give(const char* item) override { Note("give %s;", item); }
    void Found(uint8_t what, const char* who) override { Note("found %u %s;", what, who); }
};

template <class F>
static bool Until(F f, int ms = 20000) {                   // the disks of the machines on GitHub are slow now and then
    for (int i = 0; i < ms / 10; ++i) {
        if (f()) return true;
        net::Sleep(10);
    }
    return f();
}

static std::string Bytes(Kind kind, uint32_t number) {      // a whole Ping or Pong, as it goes over the network
    Writer m(kind);
    m.U32(number);
    return std::string(reinterpret_cast<const char*>(m.Frame()), m.Size());
}

static std::string Raw(uint16_t port, const std::string& bytes, bool slowly = false, int waitMs = 1500) {    // what comes back until the server hangs up
    const int c = net::Open("127.0.0.1", port, g_Never);
    std::string back;
    if (c < 0) return "no connection";
    if (slowly)
        for (char b : bytes) {
            net::Send(c, &b, 1);
            net::Sleep(2);
        }
    else net::Send(c, bytes.data(), bytes.size());
    const uint64_t end = net::Milliseconds() + waitMs;
    while (net::Milliseconds() < end) {
        char b[512];
        const int n = net::Receive(c, b, sizeof(b), 50);
        if (n < 0) {
            back += "|gone";
            break;
        }
        back.append(b, static_cast<size_t>(n));
    }
    net::Close(c);
    return back;
}
static std::string Hello(uint16_t protocol, const char* name = "Raw") {
    Writer w(Kind::Hello);
    w.U32(kMagic).U16(protocol).Text("Raw 1").Text(name);
    const uint8_t* f = w.Frame();
    return std::string(reinterpret_cast<const char*>(f), w.Size());
}
static bool Gone(const std::string& s) { return s.size() >= 5 && s.compare(s.size() - 5, 5, "|gone") == 0; }

static void Messages() {
    Writer w(Kind::Hello);
    w.U32(0x11223344).U16(0x5566).Text("Link\n");
    const uint8_t* f = w.Frame();
    const uint8_t want[] = {12, 0, 1, 0x44, 0x33, 0x22, 0x11, 0x66, 0x55, 5, 'L', 'i', 'n', 'k', '\n'};
    Check(w.Size() == sizeof(want) - 1 + 1 && f[0] == sizeof(want) - 2 && !memcmp(f + 1, want + 1, sizeof(want) - 1),
          "the bytes of a message are as written down");
    Reader r(f + 3, w.Size() - 3);
    char t[kMaxText + 1];
    const bool numbers = r.U32() == 0x11223344 && r.U16() == 0x5566;
    r.Text(t);
    Check(numbers && !strcmp(t, "Link?") && r.Done(), "read back, control characters taken out");
    const uint8_t lie[] = {200, 'a', 'b'};
    Reader cut(lie, sizeof(lie));
    cut.Text(t);
    Check(!cut.Ok() && !t[0] && cut.U32() == 0, "a text longer than its message is refused");
    Writer big(Kind::Hello);
    for (size_t i = 0; i < kMaxFrame + 10; ++i) big.U8(1);
    Check(!big.Ok() && big.Size() == kMaxFrame + 2, "a message can't grow too big");
    Writer long_(Kind::Say);
    const std::string e = "\xC3\xA9";    // é, two bytes
    std::string many = "x";
    for (int i = 0; i < 200; ++i) many += e;
    long_.Text(many.c_str());
    Reader back(long_.Frame() + 3, long_.Size() - 3);
    back.Text(t);
    Check(strlen(t) == kMaxText && many.starts_with(t) && t[kMaxText - 1] == e[1], "a text that is too long is cut");
    Writer longer(Kind::Say);
    longer.Text((e + many).c_str() + 1);
    Reader again(longer.Frame() + 3, longer.Size() - 3);
    again.Text(t);
    Writer odd(Kind::Say);
    odd.Text((many + e).substr(1).c_str());
    Reader third(odd.Frame() + 3, odd.Size() - 3);
    third.Text(t);
    Check(strlen(t) == kMaxText - 1 && t[kMaxText - 2] == e[1], "but not in the middle of a letter");
}

static void Helpers() {    // shared/text.hpp
    std::string got;
    const auto read = [&](const std::string& text) {
        got.clear();
        EachSetting(text.data(), text.size(), [&](const char* key, const char* value) { got += std::string(key) + "=" + value + ";"; });
        return got;
    };
    Check(read("\xEF\xBB\xBFserver = 192.168.0.10 \r\nport=26190\r\nplayer=\tLink\r\npassword= two words \nnothing\n=x") ==
              "server=192.168.0.10;port=26190;player=Link;password=two words;=x;",
          "connect.txt is read as an editor leaves it: with a mark in front, spaces, and either end of line");
    Check(read("a=" + std::string(100, 'x') + "\nb=1") == "a=" + std::string(63, 'x') + ";b=1;" && read("").empty() && read("\xEF\xBB").empty(),
          "too long, empty, cut off");
    uint8_t ip[4];
    Check(ReadAddress("192.168.0.10", ip) && ip[0] == 192 && ip[3] == 10 && ReadAddress("0.0.0.0", ip), "addresses");
    bool none = true;
    for (const char* a : {"", "1.2.3", "1.2.3.4.5", "1.2.3.256", "1..2.3", "a.b.c.d", "1.2.3.4 ", "00001.2.3.4", "1.2.3."}) none = none && !ReadAddress(a, ip);
    Check(none, "and what is none");
    Check(NumberAtEnd("MainField_TBox_Field_Stone_3063385243") == 3063385243u && NumberAtEnd("A_1_22") == 22 && !NumberAtEnd("A_1_x") && !NumberAtEnd("") &&
              NumberAtEnd("A_4294967295") == 4294967295u && !NumberAtEnd("A_4294967296") && !NumberAtEnd("A_99999999999999999999999"),
          "the number at the end of a name");
}

// ---- the world -------------------------------------------------------------

static Place At(const char* map, float x) {
    Place p{};
    strcpy_s(p.map, map);
    p.x = x;
    p.y = 2;
    p.z = 3;
    p.turn = 1;
    p.motion = kRun;
    return p;
}
static Other See(Client& c, const char* name) {
    Other all[kMostOthers];
    const unsigned n = c.Others(all, kMostOthers);
    for (unsigned i = 0; i < n; ++i)
        if (!strcmp(all[i].player, name)) return all[i];
    return {};
}
static void World() {
    Running s;
    const uint16_t p = s.server->Port();
    Playing a(p, "Zelda");
    Until([&] { return a.client.Now() == State::Online; });
    a.client.At(At("MainField", 10));
    net::Sleep(150);
    auto b = std::make_unique<Playing>(p, "Sidon");
    Check(Until([&] { return See(b->client, "Zelda").place.x == 10; }), "who comes later sees where the others are");
    b->client.At(At("Dungeon012", -5));
    Check(Until([&] {
              const Other o = See(a.client, "Sidon");
              return o.place.x == -5 && !strcmp(o.place.map, "Dungeon012") && o.place.motion == kRun;
          }),
          "a place reaches the others as it was");
    Check(See(a.client, "Zelda").number == 0, "nobody sees themselves");
    const uint32_t before = See(a.client, "Sidon").news;
    const uint64_t from = net::Milliseconds();
    for (int i = 0; i < 50; ++i) {
        b->client.At(At("MainField", static_cast<float>(i)));
        net::Sleep(10);
    }
    for (int i = 0; i < 1500; ++i) {
        b->client.SendAddon("x", "y", 1);
        if (i % 3 == 0) net::Sleep(1);
    }
    Until([&] { return See(a.client, "Sidon").place.x == 49; });
    const uint32_t came = See(a.client, "Sidon").news - before;
    const uint64_t most = (net::Milliseconds() - from) / 66 + 3;             // a busy PC takes longer for the loops above
    Check(See(a.client, "Sidon").place.x == 49 && came >= 4 && came <= most, "places are sent about 15 times a second, and the last one arrives");
    b.reset();
    Check(Until([&] { return See(a.client, "Sidon").number == 0; }), "who leaves is gone for the others");
    Check(!s.Said("gone silent") && !a.Shown("Connection lost"), "hundreds of messages, and nobody was taken for silent");
    Writer bad(Kind::Here);
    Place far = At("MainField", 1);
    far.x = std::bit_cast<float>(0x7fc00000u);
    bad.Where(far);
    Check(Gone(Raw(p, Hello(kProtocol) + std::string(reinterpret_cast<const char*>(bad.Frame()), bad.Size()))), "a place that is no number is not passed on");
    Check(Raw(p, Hello(kProtocol, "a/../b")).find("A name has") != std::string::npos, "a name that is no name is refused");
    Playing again(p, "zelda");
    Check(Until([&] { return a.client.Now() == State::Refused && again.client.Now() == State::Online; }),
          "the same player from the same PC takes the old place");
}

static Look Wearing(const char* head) {
    Look l{};
    strcpy_s(l.clothes[0], head);
    strcpy_s(l.clothes[1], "Armor_Default_Upper");
    strcpy_s(l.clothes[3], "Armor_Default_Extra_00");
    strcpy_s(l.clothes[5], "Item_Conductor");
    for (uint8_t& d : l.dye) d = 255;
    l.dye[0] = 3;
    strcpy_s(l.weapon[0], "Weapon_Sword_070");
    strcpy_s(l.weapon[2], "Weapon_Bow_001");
    return l;
}
static void Links() {
    Running s;
    const uint16_t p = s.server->Port();
    Playing a(p, "Zelda");
    uint8_t pose[405];
    for (size_t i = 0; i < sizeof(pose); ++i) pose[i] = static_cast<uint8_t>(i * 7);
    const auto same = [&](const Other& o) { return o.poseSize == sizeof(pose) && !memcmp(o.pose, pose, sizeof(pose)); };
    const Look look = Wearing("Armor_046_Head");
    a.client.Wears(look);
    a.client.At(At("MainField", 10), pose, sizeof(pose));
    Until([&] { return a.client.Now() == State::Online; });
    net::Sleep(200);
    Playing b(p, "Sidon");
    Check(Until([&] {
              const Other o = See(b.client, "Zelda");
              return o.placed && o.dressed && same(o) && !memcmp(&o.look, &look, sizeof(look));
          }),
          "who comes later sees what the others wear and how they stand");
    Look odd = Wearing("Armor_022_Head");
    strcpy_s(odd.weapon[0], "Obj_TreeApple_A_M_01_Trunk");
    strcpy_s(odd.weapon[1], "Weapon_Bow_001");
    b.client.At(At("MainField", 20), pose, sizeof(pose));
    b.client.Wears(odd);
    Check(Until([&] {
              const Other o = See(a.client, "Sidon");
              return o.dressed && !strcmp(o.look.clothes[0], "Armor_022_Head");
          }),
          "clothes put on later are told, too");
    const Other o = See(a.client, "Sidon");
    Check(!o.look.weapon[0][0] && !o.look.weapon[1][0] && !strcmp(o.look.weapon[2], "Weapon_Bow_001") && b.client.Now() == State::Online,
          "a branch in the hand is left out, and so is a bow in place of a shield");
    ++pose[7];
    b.client.At(At("MainField", 21), pose, sizeof(pose));
    Check(Until([&] { return same(See(a.client, "Sidon")); }), "a pose arrives as it was");
    b.client.At(At("MainField", 900), pose, sizeof(pose));
    Check(Until([&] { return See(a.client, "Sidon").place.x == 900; }) && See(a.client, "Sidon").poseSize == 0, "not from far away");
    b.client.At(At("Dungeon012", 10), pose, sizeof(pose));
    Check(Until([&] { return !strcmp(See(a.client, "Sidon").place.map, "Dungeon012"); }) && See(a.client, "Sidon").poseSize == 0, "nor from another map");
    const auto raw = [&](Writer& w) { return Gone(Raw(p, Hello(kProtocol) + std::string(reinterpret_cast<const char*>(w.Frame()), w.Size()))); };
    Writer big(Kind::Here), actor(Kind::Look), wide(Kind::Look);
    big.Where(At("MainField", 1)).Bytes(std::string(kMaxPose + 1, 'x').data(), kMaxPose + 1);
    actor.Wears(Wearing("Enemy_Ganon_Head"));
    Look l{};
    for (int i = 0; i < 6; ++i) wide.Text(i ? "" : ("Armor_" + std::string(100, '1') + "_Head").c_str()).U8(255);
    for (const auto& w : l.weapon) wide.Text(w);
    Check(raw(big) && raw(actor) && raw(wide), "a pose that is too big, an actor that is no armour, a name that is too long: sent away");
}

// ---- chests ----------------------------------------------------------------

static void Chests(const std::filesystem::path& home) {
    Check(GoodChest("MainField_TBox_Field_Stone_3063385243") && GoodChest("CDungeon_TBox_Dungeon_Stone_1"), "names of chests");
    bool none = true;
    for (const char* n :
         {"", "_TBox_Field_1", "MainField_TBox_Field_Stone", "MainField_TBox_Field_1a", "IsGet_Obj_1", "MainField_TBox_Field 1", "MainField_TBox_\n1"})
        none = none && !GoodChest(n);
    Check(none, "other flags of the game are none");
    ServerSetup setup;
    setup.port = 0;
    setup.chests = home / "chests.txt";
    const char *ore = "MainField_TBox_Field_Stone_246237684", *key = "CDungeon_TBox_Dungeon_Stone_246330360", *maracas = "MainField_TBox_Field_Wood_249226348",
               *last = "MainField_TBox_Field_Stone_257076453", *empty = "MainField_TBox_Field_Stone_262007905";
    {
        Running s(setup);
        const uint16_t p = s.server->Port();
        Playing a(p, "Zelda"), b(p, "Sidon");
        Until([&] { return s.players == 2; });
        a.client.Opened(ore, "Item_Ore_E");
        a.client.Opened(key, "KeySmall");
        a.client.Opened(maracas, "Obj_Maracas");
        a.client.Opened("IsPlayed_Demo_1", "x");
        Check(Until([&] { return b.Got((std::string(ore) + "=/Zelda;").c_str()); }), "a chest is opened for the others, without what was in it");
        b.client.Opened(ore, "Item_Ore_E");
        b.client.Opened(last, "PutRupee_Red");
        Check(Until([&] { return a.Got("Stone_257076453=/Sidon"); }) && !a.Got("Stone_246237684"), "who opens one that is open changes nothing");
        Check(!b.Got("Stone_246330360") && !b.Got("Wood_249226348"), "keys of shrines and what a quest needs stay for everyone");
        b.client.Claim(key);
        b.client.Claim(maracas);
        b.client.Claim(ore);
        Check(Until([&] { return b.Heard("Stone_246237684 0;"); }) && b.Heard("Stone_246330360 1;") && b.Heard("Wood_249226348 1;"),
              "and they are full for whoever opens them next, unlike the others");
        a.client.Opened("Made_TBox_Up_246237684", "Item_Ore_E");
        a.client.Opened("MainField_TBox_Field_Stone_938107", "");
        Check(Until([&] { return b.Got("Stone_938107="); }) && !b.Got("Made_TBox_Up"), "a chest is known by its number: another name for it is no other chest");
        Playing c(p, "Impa");
        Check(Until([&] { return c.Got("Stone_257076453="); }) && c.Got("Stone_246237684=/Zelda"), "who comes later hears of all");
    }
    std::ofstream(home / "chests.txt", std::ios::app) << "nonsense\n" << empty << " - Impa";
    setup.sharedProgression = true;
    {
        Running s(setup);
        const uint16_t p = s.server->Port();
        Check(s.Said("1 lines make no sense"), "a broken line in chests.txt is reported");
        Playing a(p, "Zelda"), b(p, "Sidon");
        Check(Until([&] { return b.Got("Wood_249226348=Obj_Maracas/Zelda;"); }) && b.Got("Stone_246237684=Item_Ore_E/Zelda;") &&
                  b.Got("Stone_262007905=/Impa;") && !b.Got("Stone_246330360"),
              "with SharedProgression they get what was in it, also after a new start");
        Check(Until([&] { return a.Got("Stone_257076453=PutRupee_Red/Sidon"); }) && !a.Got("Stone_246237684"), "nobody is told of their own");
        a.client.Opened("MainField_TBox_Field_Stone_266157088", "Item_Ore_F");
        Until([&] { return b.Got("Stone_266157088="); });
        std::ifstream in(setup.chests);
        const std::string all(std::istreambuf_iterator<char>(in), {});
        Check(all.find("Stone_262007905 - Impa\nMainField_TBox_Field_Stone_266157088 Item_Ore_F Zelda\n") != std::string::npos,
              "new ones get a line of their own, even if the last line was cut off");
    }
    {
        auto s = std::make_unique<Running>();
        const uint16_t p = s->server->Port();
        Playing a(p, "Zelda");
        Until([&] { return a.client.Pongs() >= 1; });
        s.reset();
        Until([&] { return a.client.Now() != State::Online; });
        a.client.Opened(ore, "Item_Ore_E");
        s = std::make_unique<Running>(p);
        Playing b(p, "Sidon");
        Check(Until([&] { return b.Got("Stone_246237684"); }), "one that was opened while the server was away is told later");
        a.client.Opened("MainField_TBox_Field_Stone_1", "Item_Ore_E");
        a.client.Opened("MainField_TBox_Field_Stone_246330360", "Armor_999_Head");
        Check(Until([&] { return b.Got("Stone_246330360=/Zelda"); }) && !b.Got("Stone_1=") && s->Said("in no chest: Armor_999_Head"),
              "a chest the game doesn't have is nobody's, and what lies in none isn't passed on");
        Writer bad(Kind::Opened);
        bad.Text("IsGet_PlayerStole2_1").Text("x");
        Check(Gone(Raw(p, Hello(kProtocol) + std::string(reinterpret_cast<const char*>(bad.Frame()), bad.Size()))),
              "who names something that is no chest is sent away");
    }
}

// ---- the world and fights --------------------------------------------------

static Thing LiesAt(const char* name, float x, uint32_t life = 0) {
    Thing t{};
    t.at = At("MainField", x);
    strcpy_s(t.name, name);
    t.life = life;
    return t;
}
static bool Refused(uint16_t p, Writer& w) { return Gone(Raw(p, Hello(kProtocol) + std::string(reinterpret_cast<const char*>(w.Frame()), w.Size()))); }

static void Things() {
    bool good = true, none = true;
    for (const char* n : {"MainField_Weapon_Lsword_032_3793099266", "MainField_Barrel_3864248122", "MainField_Kibako_Contain_01_12",
                          "MainField_Enemy_Bokoblin_Junior_904172580", "CDungeon_Enemy_Guardian_Mini_Junior_1", "MainField_Item_Fruit_A_7", "MainField_Pot_9"})
        good = good && GoodThing(n);
    for (const char* n : {"", "MainField", "MainField_1", "Weapon_Sword_001", "MainField_TBox_Field_Stone_246237684", "MainField_Enemy_SiteBoss_Bow_Castle_5",
                          "MainField_Enemy_GanonBeast_5", "IsGet_Obj_1", "MainField_Npc_King_4", "MainField_Weapon_Sword_070_5", "MainField_Barrel_12345678901",
                          "MainField_Bar rel_1"})
        none = none && !GoodThing(n);
    Check(good && none, "names of things that can be gone for all, and of what can't");
    Check(GoodLoose("Item_Fruit_A") && GoodLoose("Weapon_Shield_025") && !GoodLoose("Weapon_Lsheath_033") && !GoodLoose("Weapon_Quiver_001") &&
              !GoodLoose("Item_Conductor") && !GoodLoose("Enemy_Bokoblin_Junior") && !GoodLoose(""),
          "names of things that can lie around");
    const char *axe = "MainField_Weapon_Lsword_032_3793099266", *barrel = "MainField_Barrel_3864248122", *chest = "MainField_TBox_Field_Stone_246237684";
    Running s;
    const uint16_t p = s.server->Port();
    Playing a(p, "Zelda"), b(p, "Sidon");
    Until([&] { return a.Heard("rules") && b.Heard("rules"); });
    Check(Until([&] { return a.Heard("tougher 50;"); }) && a.Heard("rules 125 "), "the rules are told");
    a.client.Gone(axe);
    a.client.Gone("IsGet_Obj_1");
    Check(Until([&] { return b.Heard(axe); }) && !a.Heard("gone"), "what one takes is gone for the others");
    b.client.Gone(barrel);
    Check(Until([&] { return a.Heard(barrel); }), "and what one breaks");
    a.client.Claim(chest);
    Until([&] { return a.Heard("claim"); });
    b.client.Claim(chest);
    Check(Until([&] { return a.Heard("Stone_246237684 1;") && b.Heard("Stone_246237684 0;"); }), "only the first to open a chest gets what is in it");
    a.client.Opened(chest, "Item_Ore_E");
    Until([&] { return b.Got("Stone_246237684"); });
    a.client.Claim(chest);
    Check(Until([&] { return a.Times("Stone_246237684 1;") == 2; }), "who has opened it may do so again, with an older save");
    const uint32_t zelda = a.client.Number(), sidon = b.client.Number();
    char text[100];
    Thing sword = LiesAt("Weapon_Sword_001", 5, 1200);
    sword.power = 1;
    sword.powerBy = 9;
    b.client.Drop(77, sword);
    b.client.Drop(77, sword);    // told twice
    sprintf_s(text, sizeof(text), "drop 1 of %u/77 Weapon_Sword_001 5 1200;", sidon);
    Check(Until([&] { return a.Heard(text) && b.Heard(text); }), "what one drops lies there for all, and they learn its number, too");
    Check(Until([&] { return a.Heard("power 1 9;"); }), "with what is special about it");
    b.client.Drop(78, LiesAt("Item_Fruit_A", 6));
    Check(Until([&] { return a.Heard("drop 2 of"); }) && a.Times("Weapon_Sword_001 5") == 1, "told twice, it is still one");
    a.client.Taken(1);
    sprintf_s(text, sizeof(text), "taken 1 by %u;", zelda);
    Until([&] { return b.Heard(text); });
    b.client.Taken(1);
    net::Sleep(150);
    Check(b.Times("taken 1") == 1 && a.Times("taken 1") == 1, "it can be taken once");
    {
        Playing c(p, "Impa");
        Check(Until([&] { return c.Heard("drop 2"); }) && c.Heard("gone MainField_Weapon_Lsword_032_3793099266 0;") && c.Heard(barrel) && !c.Heard("drop 1"),
              "who comes later hears of what is gone and what lies around");
    }
    {
        Playing c(p, "Ganon");
        Until([&] { return c.Heard("rules"); });
        Thing much = LiesAt("Weapon_Sword_002", 7, 4000000000u);
        much.power = 1;
        much.powerBy = 4000000000u;
        c.client.Drop(1, much);
        Check(Until([&] { return a.Heard("Weapon_Sword_002 7 120000;power 1 60;"); }), "a weapon isn't stronger than any in the game");
        for (uint32_t i = 2; i < 400; ++i) {
            c.client.Drop(i, LiesAt("Item_Fruit_B", 8));
            if (i % 20 == 0) net::Sleep(40);
        }
        Until([&] { return a.Times("Item_Fruit_B") == 398; });
        Check(a.Times("Item_Fruit_B") == 398 && !a.Heard("taken 2 by") && a.Heard("taken 3 by 0"), "who drops very much only pushes out their own");
    }
    {
        std::string all = Hello(kProtocol);
        for (int i = 1; i <= 9000; ++i) {
            Writer w(Kind::Gone);
            w.Text(("MainField_Barrel_" + std::to_string(i)).c_str());
            all.append(reinterpret_cast<const char*>(w.Frame()), w.Size());
        }
        Raw(p, all);
        Until([&] { return b.Heard("Barrel_9000 "); });
        b.client.Gone("MainField_Barrel_7777777");
        Until([&] { return a.Heard("Barrel_7777777"); });
        Playing late(p, "Mipha");
        Check(Until([&] { return late.Heard("Barrel_7777777"); }) && late.Heard("Barrel_9000 ") && late.Heard(barrel) && late.Heard(axe) &&
                  !late.Heard("Barrel_1 "),
              "nine thousand things gone push out the oldest of whoever took most, not those of others, and new ones find room");
        Check(late.Times("gone") > 7000 && late.Times("gone") <= 8000 && s.Said("Too much is gone"), "all others are still known, and the server says so");
    }
    Writer tag(Kind::Gone), ganon(Kind::Drop), cut(Kind::Mobs), many(Kind::Mobs);
    tag.Text("MainField_LinkTagAnd_5");
    ganon.U32(1).One(LiesAt("Enemy_Ganon", 1));
    cut.U8(2).One(Mob{1, 1, 2, 3, 0, 5, 0, 0, "Wait"});
    many.U8(255);
    Check(Refused(p, tag) && Refused(p, ganon) && Refused(p, cut) && Refused(p, many), "other flags, other actors and broken lists: sent away");
    {
        ServerSetup own;
        own.port = 0;
        own.sharedWorld = false;
        own.pvp = false;
        Running o(own);
        Playing c(o.server->Port(), "Zelda"), d(o.server->Port(), "Sidon");
        Until([&] { return c.Heard("rules") && d.Heard("rules"); });
        c.client.At(At("MainField", 1));
        d.client.At(At("MainField", 2));
        Until([&] { return See(c.client, "Sidon").placed && See(d.client, "Zelda").placed; });
        c.client.Gone(axe);
        c.client.Drop(1, LiesAt("Item_Fruit_A", 1));
        c.client.Hit(5, 3);
        c.client.Strike(d.client.Number(), 4, false);
        c.client.Claim(chest);
        Until([&] { return c.Heard("claim"); });
        net::Sleep(100);
        Check(c.Heard("rules 120 ") && !d.Heard("gone") && !d.Heard("drop") && !d.Heard("hit") && !d.Heard("struck"),
              "without SharedWorld and PvP nothing of it reaches the others");
    }
}

// Between a client and the server: a cable one can pull.
struct Cable {
    std::atomic<bool> stop{false}, pulled{false}, slow{false};    // slow: at most half a megabyte a second to the server
    uint16_t port = 0;
    Cable(uint16_t to) {
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        sockets::Length size = sizeof(at);
        m_Listens = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (bind(m_Listens, reinterpret_cast<sockaddr*>(&at), size) || listen(m_Listens, 4) || getsockname(m_Listens, reinterpret_cast<sockaddr*>(&at), &size))
            printf("FAIL  a cable\n");
        port = ntohs(at.sin_port);
        m_Thread = std::thread([this, to] {
            while (!stop) One(to);
        });
    }
    ~Cable() {
        stop = true;
        m_Thread.join();
        sockets::Close(m_Listens);
    }

private:
    void One(uint16_t to) {
        sockets::Watched knock{m_Listens, POLLIN, 0};
        if (sockets::Wait(&knock, 1, 20) <= 0) return;
        const int ends[2] = {static_cast<int>(accept(m_Listens, nullptr, nullptr)), pulled ? -1 : net::Open("127.0.0.1", to, stop)};
        bool good = ends[1] >= 0;
        while (good && !stop && !pulled)
            for (int i = 0; i < 2 && good; ++i) {
                char b[4096];
                const int n = net::Receive(ends[i], b, sizeof(b), 1);
                good = n >= 0 && (!n || net::Send(ends[1 - i], b, static_cast<size_t>(n)));
                if (slow && !i && n > 0) net::Sleep(static_cast<unsigned>(n) / 512);
            }
        for (int e : ends)
            if (e >= 0) net::Close(e);
    }
    sockets::Socket m_Listens;
    std::thread m_Thread;
};

static void Lost() {
    const char* axe = "MainField_Weapon_Lsword_032_3793099266";
    auto s = std::make_unique<Running>();
    const uint16_t p = s->server->Port();
    Cable cable(p);
    Playing a(cable.port, "Zelda"), b(p, "Sidon");
    Until([&] { return a.Heard("rules") && b.Heard("rules"); });
    b.client.Drop(1, LiesAt("Item_Fruit_A", 5));
    b.client.Drop(2, LiesAt("Item_Fruit_B", 5));
    Until([&] { return a.Heard("drop 2 of"); });
    cable.pulled = true;
    Check(Until([&] { return a.Shown("Connection lost"); }), "the cable is pulled");
    a.client.Taken(1);
    Check(a.client.Gone(axe) && !b.Heard("gone"), "what happens now can't be told");
    cable.pulled = false;
    Check(Until([&] { return b.Heard("taken 1 by") && b.Heard(axe); }), "it is told as soon as the server is there again");
    Check(Until([&] { return a.Heard("rules 125 same;") && a.Times("drop 2 of") == 2; }) && a.Times("drop 1 of") == 1,
          "all that lies around is listed again, but not what we have taken meanwhile");
    cable.pulled = true;
    Until([&] { return a.client.Now() != State::Online; });
    a.client.Taken(2);
    s.reset();
    s = std::make_unique<Running>(p);
    Until([&] { return b.Times("rules") == 2; });
    b.client.Drop(3, LiesAt("Item_Fruit_C", 5));
    b.client.Drop(4, LiesAt("Item_Fruit_D", 5));
    Until([&] { return b.Heard("Item_Fruit_D"); });
    cable.pulled = false;
    Check(Until([&] { return a.Times("rules 125 new;") == 2 && a.Heard("Item_Fruit_D"); }), "after a new start of the server the numbers mean other things");
    net::Sleep(150);
    Check(!b.Heard("taken 2 by"), "so nothing is taken that only has the same number");

    Client c;
    strcpy_s(c.setup.address, "192.0.2.1");    // no machine has this one
    std::thread run([&] { c.Run(); });
    net::Sleep(300);
    const uint64_t from = net::Milliseconds();
    c.Stop();
    run.join();
    Check(net::Milliseconds() - from < 1000, "one can give up while an address doesn't answer");
}

static void WhileNobodyLooks() {    // mod/news.hpp
    static News n;
    static NewsItem i;
    const Thing apple = LiesAt("Item_Fruit_A", 1);
    for (int k = 0; k < 1000; ++k) {
        n.Hit(7, 2);
        n.Hit(8, 1);
    }
    Check(n.Next(i) && i.kind == NewsItem::kHit && i.number == 7 && i.lost == 2000 && n.Next(i) && i.lost == 1000 && !n.Next(i),
          "a thousand blows for an enemy are one");
    bool room = true;
    for (uint32_t k = 1; k <= 5000; ++k) room = room && n.Dropped(k, 1, k, apple) && n.Taken(k);
    Check(room && !n.Next(i), "what is dropped and taken again is nothing");
    for (uint32_t k = 1; k <= kMaxLoose; ++k) room = room && n.Taken(k) && n.Dropped(6000 + k, 1, k, apple);
    unsigned dropped = 0, taken = 0;
    while (n.Next(i)) {
        dropped += i.kind == NewsItem::kDropped;
        taken += i.kind == NewsItem::kTaken;
    }
    Check(room && dropped == kMaxLoose && taken == kMaxLoose, "all that can lie around at once finds room");
    n.Hit(9, 1);
    n.Taken(9);
    n.ForgetHits();
    Check(n.Next(i) && i.kind == NewsItem::kTaken && !n.Next(i), "blows can be forgotten, and nothing else");
    n.Taken(5);
    n.Hit(9, 1);
    n.Anew(true);
    n.Dropped(6, 1, 1, apple);
    n.Anew(false);
    n.Dropped(7, 1, 1, apple);
    Check(n.Next(i) && i.kind == NewsItem::kAnew && !i.sameWorld && n.Next(i) && i.kind == NewsItem::kHit && n.Next(i) && i.number == 7 && !n.Next(i),
          "joined anew, only the new list counts");
}

static void Fights() {
    Running s;
    const uint16_t p = s.server->Port();
    Playing a(p, "Zelda"), b(p, "Sidon"), far(p, "Impa");
    Until([&] { return a.Heard("rules") && b.Heard("rules") && far.Heard("rules"); });
    a.client.At(At("MainField", 0));
    b.client.At(At("MainField", 20));
    far.client.At(At("MainField", 2000));
    Until([&] { return See(b.client, "Zelda").placed && See(a.client, "Sidon").placed && See(a.client, "Impa").placed; });
    const uint32_t zelda = a.client.Number(), sidon = b.client.Number();
    const auto tell = [](Playing& who, float x, uint16_t life, uint8_t mine, const char* does = "Run") {
        Mob m{42, x, 1, 2, 0.5f, life, mine, 0, ""};
        strcpy_s(m.does, does);
        who.client.Mobs(&m, 1);
    };
    char hers[100], his[100];
    tell(a, 7, 13, 0);
    sprintf_s(hers, sizeof(hers), "mob 42 of %u at 7 life 13 Run;", zelda);
    Check(Until([&] { return b.Heard(hers); }), "an enemy moves for others as in the game of who has it");
    tell(b, 8, 13, 0);
    net::Sleep(150);
    Check(!a.Heard("mob"), "nobody else moves it");
    tell(b, 9, 13, 1, "Has space");
    sprintf_s(his, sizeof(his), "mob 42 of %u at 9 life 13 ;", sidon);
    Check(Until([&] { return a.Heard(his); }) && b.client.Now() == State::Online, "until someone nearer asks for it");
    a.client.Hit(42, 5);
    sprintf_s(hers, sizeof(hers), "hit 42 by %u -5;", zelda);
    Until([&] { return b.Heard(hers); });
    tell(b, 10, 13, 1);
    tell(a, 11, 8, 0);
    Check(Until([&] { return b.Heard("at 11 life 8"); }) && !a.Heard("at 10"), "who hits it has it, and keeps it for a while");
    Until([&] {
        tell(b, 12, 8, 0);
        net::Sleep(90);
        return a.Heard("at 12");
    });
    Check(a.Heard("at 12"), "an enemy nobody talks about any more is free again");
    Check(!far.Heard("mob") && !far.Heard("hit"), "nobody hears of enemies far away");
    b.client.Strike(zelda, 6, true);
    sprintf_s(his, sizeof(his), "struck by %u -6 1;", sidon);
    Check(Until([&] { return a.Heard(his); }) && !far.Heard("struck"), "a player is hurt, and only that one is told");
    net::Sleep(200);
    b.client.Strike(zelda, 60000, false);
    Check(Until([&] { return a.Times("struck") == 2; }) && a.Heard("-120 0;"), "not harder than anyone can hit");
    {
        Playing near(p, "Mipha");
        Until([&] { return near.Heard("rules"); });
        near.client.At(At("MainField", 21));
        Until([&] { return See(b.client, "Mipha").placed; });
        net::Sleep(200);
        const int before = a.Times("struck");
        b.client.Strike(zelda, 5, true);
        b.client.Strike(near.client.Number(), 5, true);
        b.client.Strike(near.client.Number(), 5, true);
        Check(Until([&] { return a.Times("struck") == before + 1 && near.Heard("struck"); }), "one blow hurts everyone it reaches");
        net::Sleep(100);
        Check(near.Times("struck") == 1, "but each of them once");
    }
    net::Sleep(200);
    for (int i = 0; i < 50; ++i) b.client.Strike(zelda, 1, false);
    far.client.Strike(zelda, 1, false);
    a.client.Strike(zelda, 1, false);
    a.client.Strike(999, 1, false);
    net::Sleep(200);
    Check(a.Times("struck") <= 5 && s.players == 3, "nor faster, nor from far away");
}

// ---- together --------------------------------------------------------------

struct Host final : Events {    // does what a test asks for on the server's thread, as a plugin would
    std::mutex lock;
    std::function<void()> job;
    std::atomic<bool> mayWait{true}, mayWarp{true}, mayHurt{true};
    std::string beaten;                                    // on the server's thread
    void Beaten(uint32_t who, uint32_t by) override { beaten += std::to_string(who) + "<" + std::to_string(by) + ";"; }
    void Message(uint32_t, const char*, const uint8_t*, size_t) override {
        std::lock_guard g(lock);
        if (job) job();
        job = nullptr;
    }
    bool Waiting(uint32_t, float) override { return mayWait; }
    bool Warping(uint32_t, uint32_t) override { return mayWarp; }
    bool Hurting(uint32_t, uint32_t, uint32_t) override { return mayHurt; }
    void Do(Playing& with, std::function<void()> f) {
        {
            std::lock_guard g(lock);
            job = std::move(f);
        }
        with.client.SendAddon("do", "", 0);
        Until([&] {
            std::lock_guard g(lock);
            return !job;
        });
    }
};
static void Names() {
    Host host;
    Running s(Running::Usual(0, 10000, 30000, 64), {}, &host);
    const uint16_t p = s.server->Port();
    Playing a(p, "Zelda"), b(p, "Sidon"), c(p, "Impa");
    Until([&] { return a.Heard("rules") && b.Heard("rules") && c.Heard("rules"); });
    a.client.At(At("MainField", 0));
    b.client.At(At("MainField", 1000));
    c.client.At(At("MainField", 20));
    constexpr uint8_t kAll = kTagName | kTagFind | kTagWarp | kTagFriend;
    const uint32_t zelda = a.client.Number(), sidon = b.client.Number(), impa = c.client.Number();
    Check(Until([&] { return See(a.client, "Sidon").tag == kAll && See(b.client, "Zelda").placed && See(a.client, "Impa").placed; }),
          "usually everyone sees names, and where the others are");
    a.client.WarpTo(sidon);
    Check(Until([&] { return a.Heard("warp MainField 1000;") && b.Shown("Zelda comes to you"); }), "one can go to another, who is told");
    a.client.WarpTo(sidon);
    net::Sleep(200);
    Check(a.Times("warp") == 1, "but not all the time");
    Server& server = *s.server;
    host.Do(a, [&] { server.ShowName(sidon, zelda, false); });
    Check(Until([&] { return See(a.client, "Sidon").tag == (kAll & ~kTagName); }) && See(c.client, "Sidon").tag == kAll, "a name hidden from one player");
    host.Do(a, [&] { server.LetFind(sidon, 0, false); });
    Check(Until([&] { return !See(a.client, "Sidon").placed && !See(c.client, "Sidon").placed; }) && See(b.client, "Zelda").placed,
          "who can't be found has no place for the others");
    b.client.At(At("MainField", 900));
    net::Sleep(200);
    Check(!See(a.client, "Sidon").placed, "also when they move");
    c.client.WarpTo(sidon);
    Check(Until([&] { return c.Shown("You can't go to Sidon"); }) && !c.Heard("warp"), "nor can one go to them");
    b.client.At(At("MainField", 100));
    Check(Until([&] { return See(a.client, "Sidon").place.x == 100; }), "but when they come near they are seen");
    b.client.At(At("MainField", 1000));
    Check(Until([&] { return !See(a.client, "Sidon").placed; }), "and not any more when they go");
    {
        Playing late(p, "Mipha");
        Check(Until([&] { return See(late.client, "Sidon").tag == kAll; }), "who comes later has to be told of anew");
    }
    host.Do(a, [&] { server.LetFind(0, 0, true); server.ShowName(0, 0, true); });
    Check(Until([&] { return See(a.client, "Sidon").tag == kAll && See(a.client, "Sidon").placed; }), "all back to usual");
    host.Do(a, [&] { server.SetRule("nametags", false); server.SetRule("WarpToPlayers", false); });
    Check(Until([&] { return See(a.client, "Impa").tag == (kTagFind | kTagFriend) && See(b.client, "Zelda").tag == (kTagFind | kTagFriend); }),
          "no names, no warping: rules change while playing");
    bool sharedWorld = true;
    host.Do(a, [&] { sharedWorld = server.SetRule("SharedWorld", false); server.SetRule("NameTags", true); server.SetRule("WarpToPlayers", true); });
    Check(!sharedWorld, "but not every rule can");
    net::Sleep(3000);
    Place shrine = At("CDungeon/Dungeon012", 5), air = At("MainField", 20);
    air.motion = kInTheAir;
    c.client.At(shrine);
    Until([&] { return !strcmp(See(a.client, "Impa").place.map, shrine.map); });
    a.client.WarpTo(impa);
    Check(Until([&] { return a.Shown("aren't in the same place"); }), "not into a shrine from outside");
    net::Sleep(3000);
    c.client.At(air);
    Until([&] { return See(a.client, "Impa").place.motion == kInTheAir; });
    a.client.WarpTo(impa);
    Check(Until([&] { return a.Shown("Impa is in the air"); }) && a.Times("warp") == 1, "nor to someone who is falling");
    // Hearts.
    const auto hearts = [&](Playing& of, const char* whose, int life, int most) {
        return Until([&] { const Other o = See(of.client, whose); return o.life == life && o.most == most; });
    };
    b.client.Health(7, 12);
    Check(hearts(a, "Sidon", 7, 12) && hearts(c, "Sidon", 7, 12), "everyone sees how many hearts someone has");
    host.Do(a, [&] { server.ShowName(sidon, zelda, false); });
    Until([&] { return !(See(a.client, "Sidon").tag & kTagName); });
    b.client.Health(3, 12);
    Check(hearts(c, "Sidon", 3, 12) && See(a.client, "Sidon").life == 7, "but not without the name");
    host.Do(a, [&] { server.ShowName(sidon, zelda, true); });
    Check(hearts(a, "Sidon", 3, 12), "and again when the name is back");
    b.client.Health(-5, 100000);
    Check(hearts(a, "Sidon", 0, kMostHealth), "never less than none, or more than there can be");
    b.client.Health(16, 12);
    {
        Playing late(p, "Mipha");
        Check(hearts(late, "Sidon", 16, 12), "who comes later sees them, too");
    }
    // Teams.
    b.client.At(At("MainField", 5));
    c.client.At(At("MainField", 10));
    host.Do(a, [&] { server.SetTeam(zelda, 2); server.SetTeam(sidon, 2); server.SetTeam(impa, 3); });
    Check(Until([&] { return See(a.client, "Sidon").team == 2 && See(b.client, "Impa").team == 3 && See(b.client, "Impa").place.x == 10; }),
          "everyone knows the teams");
    Until([&] { return See(c.client, "Sidon").place.x == 5; });
    a.client.Strike(sidon, 4, false);
    a.client.Strike(impa, 4, false);
    Check(Until([&] { return c.Heard("struck"); }) && !b.Heard("struck"), "a blow hurts the other team, not one's own");
    host.Do(a, [&] { server.SetRule("FriendlyFire", true); });
    net::Sleep(200);
    a.client.Strike(sidon, 4, false);
    Check(Until([&] { return b.Heard("struck"); }), "unless the server wants it");
    host.mayHurt = false;
    net::Sleep(200);
    a.client.Strike(impa, 4, false);
    net::Sleep(200);
    Check(c.Times("struck") == 1, "a plugin can turn a blow down");
}

static void LiesThere() {    // mod/lying.hpp
    using Then = Lying::Then;
    const auto until = [](Lying& l, uint64_t from, uint64_t to, bool friends, bool b) {    // in milliseconds from then on, or -1
        for (uint64_t t = from; t < to; t += 33)
            if (l.Frame(t, friends, true, b) != Then::Waits) return static_cast<int>(t - from);
        return -1;
    };
    Lying waits, alone, gives, short_, away;
    const int most = until(waits, 5000, 90000, true, false);
    Check(most >= 30000 && most < 30100 && waits.Frame(90000, true, true, false) == Then::Dies && !waits.Left(90000), "he lies there for half a minute");
    until(alone, 5000, 10000, true, false);
    const int left = until(alone, 10000, 90000, false, false);
    Check(left >= 2900 && left < 3100, "less when no friend is near any more");
    Check(until(gives, 5000, 90000, true, true) < 1100 && until(short_, 5000, 5800, true, true) < 0 && until(short_, 5800, 9000, true, false) < 0,
          "or when B is held, not only pressed");
    Check(away.Frame(5000, true, true, false) == Then::Waits && away.Left(6000) == 29000 && away.Frame(5033, true, false, false) == Then::Up,
          "without the server he gets up");
    Helping h;
    int asked = 0;
    for (uint64_t t = 1000; t < 3900; t += 33) asked += h.Frame(t, 7);
    const bool early = asked != 0;
    for (uint64_t t = 3900; t < 5800; t += 33) asked += h.Frame(t, 7);
    Check(!early && asked == 2 && h.Done(5800) == 1, "a friend asks for him after three seconds, and again");
    Check(!h.Frame(5833, 0) && h.Done(5833) == 0 && !h.Frame(5866, 7) && h.Done(5866 + 1500) == 0.5f, "from the beginning when they have gone away");
}

static void HelpingUp() {
    Host host;
    Running s(Running::Usual(0, 10000, 30000, 64), {}, &host);
    const uint16_t p = s.server->Port();
    Playing a(p, "Zelda"), b(p, "Sidon"), c(p, "Impa");
    Until([&] { return a.Heard("rules") && b.Heard("rules") && c.Heard("rules"); });
    a.client.At(At("MainField", 0));
    b.client.At(At("MainField", 5));
    c.client.At(At("MainField", 20));
    const uint32_t zelda = a.client.Number(), sidon = b.client.Number(), impa = c.client.Number();
    const auto down = [](Playing& of, const char* whose) { return See(of.client, whose).down; };
    a.client.HelpUp(sidon);                                // who isn't down
    net::Sleep(200);
    b.client.Down(true);
    Check(Until([&] { return down(a, "Sidon") && down(c, "Sidon"); }) && !b.Heard("helped"), "everyone sees who is down");
    {
        Playing late(p, "Mipha");
        Check(Until([&] { return down(late, "Sidon"); }), "who comes later, too");
    }
    c.client.HelpUp(sidon);
    net::Sleep(200);
    Check(down(a, "Sidon") && !b.Heard("helped"), "nobody can help from afar");
    Server& server = *s.server;
    host.Do(a, [&] { server.SetTeam(zelda, 1); server.SetTeam(sidon, 2); });
    Check(Until([&] { return !(See(a.client, "Sidon").tag & kTagFriend) && !(See(b.client, "Zelda").tag & kTagFriend); }), "another team is no friend");
    a.client.HelpUp(sidon);
    net::Sleep(200);
    Check(!b.Heard("helped"), "and can't help");
    host.Do(a, [&] { server.SetTeam(zelda, 2); });
    Until([&] { return (See(a.client, "Sidon").tag & kTagFriend) != 0; });
    a.client.Down(true);
    Until([&] { return down(c, "Zelda"); });
    a.client.HelpUp(sidon);
    net::Sleep(200);
    Check(!b.Heard("helped"), "nor can who is down as well");
    a.client.Down(false);
    Until([&] { return !down(c, "Zelda"); });
    a.client.HelpUp(sidon);
    char by[40];
    sprintf_s(by, sizeof(by), "helped by %u;", zelda);
    Check(Until([&] { return b.Heard(by) && !down(a, "Sidon") && !down(c, "Sidon"); }), "a friend next to them helps them up");
    b.client.Down(false);                                  // as the mod does then
    // Beaten.
    host.Do(a, [&] { server.SetTeam(zelda, 0); server.SetTeam(sidon, 0); });
    a.client.Beaten(sidon);
    c.client.Strike(sidon, 4, false);
    Until([&] { return b.Heard("struck"); });
    b.client.Down(true);
    Until([&] { return down(a, "Sidon"); });
    b.client.Beaten(impa);
    b.client.Beaten(impa);
    Check(Until([&] { return !down(a, "Sidon"); }), "who is beaten doesn't lie there any more");
    std::string beaten;
    host.Do(a, [&] { beaten = host.beaten; });
    Check(beaten == std::to_string(zelda) + "<0;" + std::to_string(sidon) + "<" + std::to_string(impa) + ";",
          "the server knows who has beaten whom, once, and only if they have hit them");
    host.Do(a, [&] { server.SetRule("HelpUp", false); });
    Until([&] { return b.Heard("now 95;"); });
    b.client.Down(false);
    net::Sleep(100);
    b.client.Down(true);
    net::Sleep(200);
    Check(!down(a, "Sidon"), "without the rule nobody can be helped");
}

// ---- the blood moon ----------------------------------------------------------

static void MoonInAGame() {                                // mod/moon.hpp
    using Do = OneMoon::Do;
    OneMoon m;
    m.Joined();
    Check(m.Frame(true, 0.1f, true, 5000) == Do::Nothing &&
              m.Frame(true, 0.6f, true, 5000) == Do::Tell && m.Frame(true, 0.7f, true, 9000) == Do::Nothing,
          "a blood moon tonight is told once, but not right after midnight");
    m.Heard(true);
    m.Heard(false);
    Check(m.Frame(true, 23.99f, true, 9000) == Do::Nothing && m.Frame(true, 0.8f, true, 9500) == Do::Nothing, "nor again while the night isn't over here");
    m.Frame(false, 0.9f, true, 9500);
    Check(m.Frame(true, 1, true, 9600) == Do::Tell, "the next one is");
    OneMoon o;
    o.Joined();
    o.Heard(true);
    Check(o.Frame(false, 12, false, 5000) == Do::Nothing && o.Frame(false, 23.95f, true, 5000) == Do::Nothing && o.Frame(false, 12, true, 5000) == Do::Put &&
              o.Frame(false, 12, true, 5500) == Do::Nothing && o.Frame(false, 12, true, 6100) == Do::Put && o.Frame(true, 12, true, 9000) == Do::Nothing,
          "another player's comes here, too, if the story is so far and it isn't too late");
}

static void BloodMoon() {
    {
        ServerSetup setup;
        setup.say = [](const std::string&) {};
        Check(!Server(setup).SetMoon(), "no blood moon where nobody is");
    }
    MoonInAGame();
    ServerSetup setup = Running::Usual(0, 10000, 30000, 64);
    setup.hour = 20;
    Host host;
    Running s(setup, {}, &host);
    const uint16_t p = s.server->Port();
    Server& server = *s.server;
    Playing a(p, "Zelda"), b(p, "Sidon");
    Until([&] { return a.Heard("rules") && b.Heard("rules"); });
    const char* mob = "MainField_Enemy_Bokoblin_Junior_1234";
    a.client.Gone(mob);
    Until([&] { return b.Heard(mob); });
    host.Do(a, [&] { server.SetHour(2, true); });
    a.client.Moon();
    Check(Until([&] { return a.Heard("moon 1;") && b.Heard("moon 1;"); }) && !b.Heard("moon 0"), "a blood moon for one is one for all");
    {
        Playing c(p, "Impa");
        Check(Until([&] { return c.Heard("moon 1;"); }) && Until([&] { return c.Heard(mob); }),
              "also for who comes later, and what is gone is gone until then");
    }
    host.Do(a, [&] { server.SetHour(1, false); });
    net::Sleep(100);
    Check(!b.Heard("moon 0"), "a clock that is set back is no midnight");
    b.client.Waited(0.5f);
    Check(Until([&] { return a.Heard("moon 0;") && b.Heard("moon 0;"); }), "who waits until after midnight has brought it");
    {
        Playing c(p, "Impa");
        Until([&] { return c.Heard("rules"); });
        net::Sleep(200);
        Check(!c.Heard(mob) && !c.Heard("moon"), "then nothing is gone any more");
    }
    b.client.Moon();
    net::Sleep(200);
    Check(a.Times("moon 1;") == 1, "a late one of a single player isn't one for all again");
    host.Do(a, [&] { server.SetMoon(); server.SetHour(23.9995, false); });
    Check(Until([&] { return a.Times("moon 1;") == 2 && a.Times("moon 0;") == 2; }), "a plugin may make one, and the clock itself comes to midnight");
    bool made = true;
    host.Do(a, [&] { server.SetRule("SharedTime", false); made = server.SetMoon(); });
    Check(!made, "none without the same time for all");
}

// ---- shrines and towers -----------------------------------------------------

static void FoundThings(const std::filesystem::path& home) {
    ServerSetup setup;
    setup.port = 0;
    setup.found = home / "found.txt";
    setup.sharedDiscoveries = true;
    {
        Running s(setup);
        const uint16_t p = s.server->Port();
        Playing a(p, "Zelda"), b(p, "Sidon");
        Until([&] { return s.players == 2; });
        a.client.Found(12);
        a.client.Found(kFirstTower + 3);
        a.client.Found(kFirstTower + kStoryTower);
        Check(Until([&] { return b.Heard("found 12 Zelda;found 123 Zelda;"); }) && !b.Heard("found 127"),
              "what one finds the others hear of, but the story's tower");
        b.client.Found(12);
        b.client.Found(0);
        Check(Until([&] { return a.Heard("found 0 Sidon;"); }) && !a.Heard("found 12 "), "each only once");
        Playing c(p, "Impa");
        Check(Until([&] { return c.Heard("found 0 ;found 12 ;found 123 ;"); }), "who comes later hears of all");
    }
    std::ofstream(home / "found.txt", std::ios::app) << "tower 07 Zelda\nshrine 120 Zelda\ntower 16 Zelda\nshrine 5\ncave 1 Zelda\nshrine 044 Mipha";
    setup.sharedDiscoveries = false;
    {
        Host host;
        Running s(setup, {}, &host);
        const uint16_t p = s.server->Port();
        Check(s.Said("5 lines make no sense"), "broken lines in found.txt are reported");
        Playing a(p, "Zelda"), b(p, "Sidon");
        Until([&] { return s.players == 2 && a.Heard("rules") && b.Heard("rules"); });
        b.client.Found(50);
        net::Sleep(200);
        Check(!a.Heard("found"), "without SharedDiscoveries nobody hears of anything");
        host.Do(a, [&] { s.server->SetRule("SharedDiscoveries", true); });
        Check(Until([&] { return a.Heard("found 0 ;found 12 ;found 44 ;found 123 ;"); }) && !a.Heard("found 50"), "until a plugin turns it on");
    }
}

static void TimeAndWeather() {
    using namespace clock_right;
    Check(What(12, 12.05f, false) == kFine && What(12, 11.95f, false) == kFine && What(0.02f, 23.98f, false) == kFine,
          "a clock that is nearly right is left alone");
    Check(What(12, 14, false) == kSet && What(14, 12, false) == kSet && What(1, 23, false) == kSet, "else it is set, without a new day when it goes back");
    Check(What(23, 1, false) == kPass && What(22, 5, true) == kPass && What(12, 21, true) == kPass, "a day ends when midnight is passed");
    Check(What(5.02f, 5, true) == kFine && What(-1, 5, true) == kFine && Later(23.5f, 1) == 0.5f, "but not twice, and not without a clock");

    Host host;
    ServerSetup setup = Running::Usual(0, 10000, 30000, 64);
    setup.hour = 22.5;
    Running s(setup, {}, &host);
    const uint16_t p = s.server->Port();
    Playing a(p, "Zelda"), b(p, "Sidon"), c(p, "Impa");
    Check(Until([&] { return a.Heard("time 22 0;") && b.Heard("time 22 0;") && c.Heard("time 22 0;"); }), "who comes is told the time");
    a.client.Waited(5);
    Check(Until([&] { return b.Heard("time 5 1;") && a.Heard("time 5 0;") && b.Shown("Zelda has waited until 5:00"); }),
          "one waits, and it is morning for all");
    Check(!a.Shown("has waited"), "without telling themself");
    a.client.Waited(12);
    Check(Until([&] { return a.Times("time 5 0;") == 2; }) && !b.Heard("time 12"), "not again and again");
    host.mayWait = false;
    c.client.Waited(12);
    Check(Until([&] { return c.Heard("time 5 0;"); }) && !b.Heard("time 12"), "a plugin can keep the time as it is");
    Server& server = *s.server;
    host.Do(a, [&] { server.SetHour(18, false); });
    Check(Until([&] { return a.Heard("time 18 0;") && b.Heard("time 18 0;"); }), "or set it");

    a.client.Weather(3, 0);
    Until([&] { return a.client.Pongs() > 0; });
    net::Sleep(100);
    b.client.Weather(3, kNatural);
    Check(Until([&] { return b.Heard("weather 3 0;"); }), "who comes into a region gets the weather that is there");
    c.client.Weather(4, kNatural);
    c.client.Weather(4, 2);
    b.client.Weather(3, 5);
    a.client.Weather(3, 7);
    Check(Until([&] { return b.Heard("weather 3 7;"); }) && !a.Heard("weather 3 5;") && !c.Heard("weather"),
          "the first one there says what it is, and nobody elsewhere hears of it");
    a.client.Weather(kNoClimate, kNatural);
    Check(Until([&] { return b.Heard("weather 3 255;"); }), "when they go into a shrine it is up to the next one");
    b.client.Weather(3, 1);
    a.client.Weather(3, kNatural);
    Check(Until([&] { return a.Heard("weather 3 1;"); }), "and they get theirs when they are back");
    a.client.Weather(4, kNatural);
    b.client.Weather(4, kNatural);
    Until([&] { return a.Heard("weather 4 2;") && b.Heard("weather 4 2;"); });
    const int before = b.Times("weather 3");
    b.client.Weather(3, kNatural);
    b.client.Weather(3, 6);
    net::Sleep(200);
    a.client.Weather(3, kNatural);
    Check(Until([&] { return a.Heard("weather 3 6;"); }) && b.Times("weather 3") == before,
          "back in a region that nobody else is in, it is up to them");
    host.Do(a, [&] { server.SetWeather(3); });
    Check(Until([&] { return a.Heard("weather 255 3;") && b.Heard("weather 255 3;") && c.Heard("weather 255 3;"); }), "a plugin makes it rain for all");
    {
        Playing late(p, "Mipha");
        Check(Until([&] { return late.Heard("weather 255 3;"); }), "for later ones, too");
    }
    host.Do(a, [&] { server.SetWeather(200); });
    Check(Until([&] { return a.Heard("weather 255 255;") && c.Heard("weather 255 255;"); }), "until it is as the game wants again");
    host.Do(a, [&] { server.SetRule("SharedTime", false); });
    Check(Until([&] { return a.Heard("now 53;"); }), "everyone hears that a rule has changed");
    Writer bad(Kind::Weather);
    bad.U8(77).U8(1);
    Check(Gone(Raw(p, Hello(kProtocol) + std::string(reinterpret_cast<const char*>(bad.Frame()), bad.Size()))),
          "a region that doesn't exist is no message of ours");
}

static void WeatherHere() {    // mod/climates.hpp
    Climates w;
    std::string told;
    bool online = true;
    uint64_t now = 100;
    const auto frames = [&](uint8_t climate, uint8_t weather, int n = 10, bool byItself = true) {
        uint8_t ask = 0;
        for (int i = 0; i < n; ++i)
            ask = w.Frame(climate, weather, byItself, ++now, 5, [&](uint8_t c, uint8_t what) {
                if (online) told += std::to_string(c) + ":" + std::to_string(what) + " ";
                return online;
            });
        return ask;
    };
    const auto said = [&] { return std::exchange(told, ""); };
    Check(frames(3, 0) == kNatural && said() == "3:255 3:0 ", "the server hears where one is, and then what the weather is");
    frames(3, 2, 3);
    frames(3, 0, 20);
    Check(said().empty(), "not of what lasts only a moment");
    frames(3, 2, 20, false);
    Check(said().empty(), "nor of a cutscene's");
    frames(3, 2);
    Check(said() == "3:2 ", "but of what stays");
    w.Heard(3, 5);
    Check(frames(3, 2) == 5 && said().empty(), "another's weather is asked for");
    Check(frames(4, 5) == kNatural && said() == "4:255 4:5 ", "in another region it is one's own again");
    Check(frames(3, 1) == kNatural && said() == "3:255 3:1 ", "and back in the first one what was heard long ago doesn't count");
    w.Heard(3, 5);
    frames(3, 1);
    w.Heard(3, kNatural);
    Check(frames(3, 1) == kNatural && said() == "3:255 3:1 ", "when the other leaves it is one's own, and told");
    w.Heard(kNoClimate, 2);
    Check(frames(3, 1) == 2 && frames(4, 1) == 2 && frames(kNoClimate, 1) == kNatural && frames(3, 1) == 2,
          "for all regions, wherever one goes, but not inside");
    said();
    w.Joined();
    online = false;
    frames(3, 1);
    online = true;
    Check(said().empty() && frames(3, 1) == kNatural && said() == "3:255 3:1 ", "what couldn't be told is told later");
}

// The example of the ServerSDK, played by two.
static void Game(const std::filesystem::path& home, const char* plugins) {
    std::filesystem::create_directories(home / "plugins" / "HideAndSeek");
    std::filesystem::copy_file(std::filesystem::path(plugins) / kHide, home / "plugins" / kHide);
    std::ofstream(home / "plugins" / "HideAndSeek" / "config.cfg") << "SecondsBetween = 5\nSecondsToHide = 5\nSecondsToSeek = 60\n";
    ServerSetup setup;
    setup.port = 0;
    setup.pvp = false;    // the game switches it on
    Running s(setup, home / "plugins");
    Check(s.Said("plugin HideAndSeek 1.2"), "the example is loaded");
    Playing a(s.server->Port(), "Zelda");
    Until([&] { return a.Heard("rules"); });
    Playing b(s.server->Port(), "Sidon");
    Until([&] { return b.Heard("rules"); });
    a.client.At(At("MainField", 0));
    b.client.At(At("MainField", 10));
    net::Sleep(200);
    a.client.Strike(b.client.Number(), 4, false);
    net::Sleep(200);
    Check(!b.Heard("struck") && !a.Shown("Zelda seeks!"), "nobody is hurt before the game, either");
    Check(Until([&] { return a.Shown("Zelda seeks!") && b.Shown("Zelda seeks!"); }, 9000), "it begins when two are there");
    Check(Until([&] { return !See(a.client, "Sidon").tag && See(a.client, "Sidon").team == 2; }), "no name, no place, two teams");
    Check(Until([&] { return b.Heard("count Hide! 5;board 1 hidden, looking for them:|Zelda=;"); }), "a countdown, and a board with who seeks");
    a.client.Strike(b.client.Number(), 4, false);
    net::Sleep(300);
    Check(!b.Shown("has found") && !b.Heard("struck"), "nobody is found, or hurt, before the time");
    Until([&] { return a.Shown("Zelda is coming!"); }, 9000);
    a.client.Strike(b.client.Number(), 4, false);
    Check(Until([&] { return b.Shown("Zelda has found Sidon") && b.Shown("All were found!"); }) && !b.Heard("struck"), "a hit finds, and doesn't hurt");
    Check(Until([&] { return b.Heard("board ;count  0;"); }), "the board goes");
    Check(Until([&] { return See(a.client, "Sidon").tag == 15 && !See(a.client, "Sidon").team; }), "then all is as before");
    auto c = std::make_unique<Playing>(s.server->Port(), "Impa");
    Check(Until([&] { return a.Shown("Sidon seeks!") && a.Heard("board 2 hidden, looking for them:|Sidon=;"); }, 9000), "and the next one seeks");
    c.reset();
    Check(Until([&] { return a.Heard("board 1 hidden, looking for them:|Sidon=;"); }), "who leaves isn't counted any more");
}

// Another one: points for enemies.
static void Hunt(const std::filesystem::path& home, const char* plugins) {
    std::filesystem::create_directories(home / "hunt" / "Hunt");
    std::filesystem::copy_file(std::filesystem::path(plugins) / kHunt, home / "hunt" / kHunt);
    std::ofstream(home / "hunt" / "Hunt" / "config.cfg") << "SecondsBetween = 1\nSeconds = 10\n";
    Running s(ServerSetup{.port = 0}, home / "hunt");
    Playing a(s.server->Port(), "Zelda");
    Until([&] { return a.Heard("rules"); });
    Playing b(s.server->Port(), "Sidon");
    Check(Until([&] { return a.Heard("count Hunt 10;") && b.Heard("|Zelda=0|Sidon=0;"); }, 5000), "a hunt begins with a board and a countdown");
    b.client.Gone("MainField_Enemy_Lynel_Junior_11");
    a.client.Gone("MainField_Enemy_Bokoblin_Middle_12");
    a.client.Gone("MainField_Barrel_13");
    Check(Until([&] { return a.Heard("board Hunt|Sidon=20|Zelda=2;"); }), "better enemies give more points, and the best hunter is the first");
    {
        Playing c(s.server->Port(), "Impa");
        Check(Until([&] { return a.Heard("|Zelda=2|Impa=0;"); }), "who comes later is on the board");
    }
    Check(Until([&] { return a.Times("board Hunt|Sidon=20|Zelda=2;") == 2; }), "who leaves isn't any more");
    Check(Until([&] { return a.Shown("Sidon wins the hunt with 20 points") && b.Heard("give PutRupee_Gold;"); }, 14000) && !a.Heard("give"),
          "who has most gets a prize");
}

// ---- logins and saves ------------------------------------------------------

struct Store final : SaveStore {
    std::mutex lock;
    std::map<std::string, std::string> files, changed, round;
    bool ready = false;
    int clears = 0, kept = 0, breaks = 0;
    std::map<std::string, std::string>::iterator at;
    std::string current;
    void Clear() override {
        std::lock_guard g(lock);
        files.clear();
        ++clears;
    }
    bool Put(const char* f, size_t at_, const uint8_t* d, size_t n, size_t whole) override {
        std::lock_guard g(lock);
        if (n && breaks-- > 0) return false;               // the connection ends in the middle of it
        std::string& s = files[f];
        s.resize(whole);
        if (n) memcpy(s.data() + at_, d, n);
        return at_ + n <= whole;
    }
    void Ready() override {
        std::lock_guard g(lock);
        ready = true;
    }
    bool Changed() override {
        std::lock_guard g(lock);
        if (changed.empty()) return false;
        round = std::move(changed);
        changed.clear();
        at = round.begin();
        return true;
    }
    bool Next(char (&f)[64], size_t& n) override {
        std::lock_guard g(lock);
        if (at == round.end()) return false;
        strcpy_s(f, at->first.c_str());
        current = at->second;
        n = current.size();
        ++at;
        return true;
    }
    size_t Get(size_t from, uint8_t* to, size_t most) override {
        const size_t n = std::min(most, current.size() - from);
        memcpy(to, current.data() + from, n);
        return n;
    }
    void Done(bool ok) override {
        std::lock_guard g(lock);
        if (ok) ++kept;
        else
            for (auto& [k, v] : round) changed.emplace(k, v);
        round.clear();
        at = round.end();
    }
    void Write(const char* f, std::string c) {
        std::lock_guard g(lock);
        files[f] = c;
        changed[f] = std::move(c);
    }
    bool Is(const char* f, const std::string& c) {
        std::lock_guard g(lock);
        return ready && files.contains(f) && files[f] == c;
    }
    template <class T>
    T Look(T Store::* m) {
        std::lock_guard g(lock);
        return this->*m;
    }
};

static void Hashes() {
    const auto hex = [](const Digest& d) {
        char s[65];
        for (int i = 0; i < 32; ++i) sprintf_s(s + 2 * i, 3, "%02x", d.b[i]);
        return std::string(s);
    };
    Check(hex(Hash("abc", 3)) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 as in the standard");
    Check(hex(Hmac("Jefe", 4).Of("what do ya want for nothing?", 28)) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843",
          "HMAC as in RFC 4231");
    const uint8_t salt[] = {'s', 'a', 'l', 't'};
    Check(hex(Pbkdf2("password", salt, 4, 4096)) == "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a", "PBKDF2 with a known result");
    for (const char* n : {"option.sav", "0/game_data.sav", "tracker/trackblock00.sav"}) Check(GoodSaveName(n), n);
    bool none = true;
    for (const char* n : {"", "/a", "a/", "../a", "a/../b", "a/b/c", "a\\b", "c:a", "a..b", ".a", "a.", "a/.b", "A"}) none = none && !GoodSaveName(n);
    Check(none, "names that lead out of the folder are refused");
}

static void NotNow(const std::filesystem::path& home);
static ServerSetup Keeping(const std::filesystem::path& home, uint16_t port = 0) {
    ServerSetup s;
    s.port = port;
    s.allowClientSaves = false;
    s.players = home / "players";
    return s;
}
struct Picky final : Events {
    bool Saving(uint32_t, const std::string& file, const std::string&) override { return file != "cheat.sav"; }
};
struct Doorman final : Events {
    std::atomic<bool> shut{false};
    bool Joining(const std::string&, const std::string&, std::string& why) override { why = "Too late"; return !shut; }
};
static void SecondLogin(const std::filesystem::path& home) {          // of somebody who is there already
    Doorman door;
    ServerSetup setup = Keeping(home / "second");
    setup.mostPlayers = 1;
    Running s(setup, {}, &door);
    Store store, other;
    Playing a(s.server->Port(), "Zelda", "Triforce 1", &store);
    Until([&] { return a.client.Now() == State::Online; });
    store.Write("option.sav", "music");
    Until([&] { return store.Look(&Store::kept) == 1; });
    door.shut = true;
    {
        Playing b(s.server->Port(), "Zelda", "Triforce 1", &other);
        Check(Until([&] { return b.Shown("Too late"); }) && a.client.Now() == State::Online,
              "who is refused by a plugin doesn't push out their first connection");
    }
    door.shut = false;
    const auto save = home / "second" / "players" / "zelda+" / "save";
    std::filesystem::rename(save, home / "away");
    std::ofstream(save) << "no folder";
    {
        Playing b(s.server->Port(), "Zelda", "Triforce 1", &other);
        Check(Until([&] { return b.Shown("can't be read"); }) && a.client.Now() == State::Online, "nor does one whose save can't be read");
    }
    std::filesystem::remove(save);
    std::filesystem::rename(home / "away", save);
    other.breaks = 1;
    Playing b(s.server->Port(), "Zelda", "Triforce 1", &other);
    Check(Until([&] { return other.Is("option.sav", "music"); }) && a.Shown("from somewhere else"), "one that is let in does, also on a full server");
    Check(other.Look(&Store::clears) == 2, "a save that doesn't come whole the first time comes anew");
}

static void NewAccount(const std::filesystem::path& home) {
    const Accounts all(home / "new");
    Account a{}, back{};
    Accounts::Random(a.salt, kSalt);
    a.rounds = kRounds;
    a.stored = StoredOf(KeyOf("x", a.salt, 2));
    const auto at = home / "new" / "zelda+";
    std::filesystem::create_directories(at / "account.new" / "in the way");
    Check(!all.Add("Zelda", a) && !std::filesystem::exists(at / "account.txt"), "an account that can't be written leaves nothing");
    std::filesystem::remove_all(at / "account.new");
    Check(all.Add("Zelda", a) && all.Find("zelda", back) && !memcmp(back.stored.b, a.stored.b, 32) && !std::filesystem::exists(at / "account.new") &&
              !all.Add("Zelda", a), "so that it works later, and once");
}

static void Saves(const std::filesystem::path& home) {
    std::string big(1027248, 0);
    for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<char>(i * 7 + i / 251);
    uint16_t port;
    {
        Running s(Keeping(home));
        port = s.server->Port();
        {
            Store store;
            Playing a(port, "Zelda", "", &store);
            Check(Until([&] { return a.client.Now() == State::NeedsPassword; }) && !a.client.Known(), "a new player is asked to choose a password");
            a.client.GivePassword("Triforce 1");
            Check(a.client.Now() != State::NeedsPassword, "once");
            Check(Until([&] { return store.Look(&Store::ready); }) && store.Look(&Store::files).empty() && a.client.SavesOnServer(),
                  "and gets in, with nothing saved yet");
            store.Write("0/game_data.sav", big);
            store.Write("option.sav", "sound");
            store.Write("empty.sav", "");
            Check(Until([&] { return store.Look(&Store::kept) == 1; }), "a save is sent and kept");
        }
        {
            Store store;
            Playing a(port, "ZELDA", "wrong", &store);
            Check(Until([&] { return a.client.Now() == State::NeedsPassword; }) && a.client.Known() && a.Shown("Wrong password") && !store.Look(&Store::ready),
                  "a wrong password doesn't get in, and is asked for again");
            a.client.GivePassword("Triforce 2");
            Check(Until([&] { return a.client.Now() == State::NeedsPassword; }), "as often as it takes");
            a.client.GivePassword("Triforce 1");
            Check(Until([&] { return store.Is("0/game_data.sav", big) && store.Is("option.sav", "sound") && store.Is("empty.sav", ""); }),
                  "the right one does, and gets the save back as it was");
        }
        bool found = false;
        for (const auto& f : std::filesystem::recursive_directory_iterator(home)) {
            std::ifstream in(f.path(), std::ios::binary);
            if (f.is_regular_file()) found = found || std::string(std::istreambuf_iterator<char>(in), {}).find("Triforce") != std::string::npos;
        }
        Check(!found, "the password is nowhere on the server's disk");
        Check(Gone(Raw(port, Hello(kProtocol, "Zelda") + Bytes(Kind::Ping, 1))), "nothing works before the login");
    }
    {
        auto s = std::make_unique<Running>(Keeping(home, port));
        Store store;
        Playing a(port, "Zelda", "Triforce 1", &store);
        Check(Until([&] { return store.Is("0/game_data.sav", big); }), "the save is there after the server was started anew");
        s.reset();
        Until([&] { return a.client.Now() != State::Online; });
        store.Write("option.sav", "music");
        net::Sleep(100);
        s = std::make_unique<Running>(Keeping(home, port));
        Check(Until([&] { return store.Look(&Store::kept) == 1; }) && store.Look(&Store::clears) == 1 && store.Is("option.sav", "music"),
              "saved while the server was away: sent when it is back, not overwritten");
    }
    {
        Picky picky;
        Running s(Keeping(home, port), {}, &picky);
        Store store;
        Playing a(port, "Zelda", "Triforce 1", &store);
        Until([&] { return store.Look(&Store::ready); });
        std::filesystem::rename(home / "players", home / "away");
        std::ofstream(home / "players") << "in the way";
        store.Write("option.sav", "silence");
        Check(Until([&] { return a.Shown("couldn't keep your save"); }) && !store.Look(&Store::kept), "a player hears of it when the server can't write");
        std::filesystem::remove(home / "players");
        std::filesystem::rename(home / "away", home / "players");
        Check(Until([&] { return store.Look(&Store::kept) == 1; }), "and it is sent again until the server can");
        store.Write("cheat.sav", "x");
        Check(Until([&] { return a.Shown("doesn't want this save"); }), "a save that a plugin turns down isn't called kept");
        store.Write("option.sav", "drums");
        Check(Until([&] { return store.Look(&Store::kept) == 3; }), "the next one is");
        const Accounts all(home / "players");
        const auto at = home / "players" / "zelda+";
        const auto load = [&] { SaveFiles f; return all.Load("Zelda", f) ? f : SaveFiles{}; };
        const SaveFiles before = load();
        Check(before.size() == 3 && before.at("option.sav") == "drums" && before.at("0/game_data.sav") == big && !before.contains("cheat.sav"),
              "what hasn't changed is still there");
        std::filesystem::rename(at / "save", at / "save.old");
        std::filesystem::create_directories(at / "save.new");
        std::ofstream(at / "save.new" / "option.sav") << "half";
        Check(load() == before, "stopped in the middle of a change, the server goes back to the old save as a whole");
        using Kept = Accounts::Kept;
        Check(all.Keep("Zelda", {{"option.sav", "end"}}) == Kept::Yes && load().size() == 3 && !std::filesystem::exists(at / "save.old") &&
                  !std::filesystem::exists(at / "save.new"),
              "and leaves nothing lying about");
        SaveFiles much;
        for (char c = '0'; c < '8'; ++c) much[std::string(1, c) + "/big.sav"] = std::string(kMaxSaveFile, c);
        const SaveFiles sound = load();
        Check(all.Keep("Zelda", much) == Kept::NoRoom && load() == sound, "nobody can fill the disk: what is too much for one player isn't kept");
        for (int i = 0; i < 10; ++i) store.Write((std::to_string(i) + "/big.sav").c_str(), std::string(1500 * 1024, 'b'));
        Until([&] { return store.Look(&Store::kept) == 4; });
        for (int i = 0; i < 10; ++i) store.Write((std::to_string(i) + "/more.sav").c_str(), std::string(1500 * 1024, 'b'));
        Until([&] { return store.Look(&Store::kept) == 5; });
        store.Write("9/last.sav", std::string(3 * 1024 * 1024, 'b'));
        Check(Until([&] { return a.Shown("more than the server keeps"); }), "and they are told");
    }
    {
        Running s(Keeping(home, port));
        const auto open = [&](const char* name) {
            const int c = net::Open("127.0.0.1", port, g_Never);
            const std::string h = Hello(kProtocol, name);
            net::Send(c, h.data(), h.size());
            return c;
        };
        const auto answer = [](int c) {
            std::string back;
            char b[512];
            for (int i = 0; i < 40; ++i) {
                const int n = net::Receive(c, b, sizeof(b), 50);
                if (n < 0) break;
                back.append(b, static_cast<size_t>(n));
            }
            net::Close(c);
            return back;
        };
        std::vector<int> many;
        for (int i = 0; i < 12; ++i) many.push_back(open("Zelda"));
        net::Sleep(200);
        Writer guess(Kind::Login);
        guess.Bytes(std::string(kNonce + 32, 'x').data(), kNonce + 32);
        for (int c : many) net::Send(c, guess.Frame(), guess.Size());
        int wrong = 0, wait = 0;
        for (int c : many) {
            const std::string back = answer(c);
            wrong += back.find("Wrong password") != std::string::npos;
            wait += back.find("Too many wrong") != std::string::npos;
        }
        Check(wrong == 5 && wait == 3, "five guesses, however many connections; and no more than eight of those at once");
    }
    {
        Running s(Keeping(home, port));
        int in = 0;
        for (int i = 0; i < 14; ++i) {
            Writer w(Kind::Register);
            w.Bytes(std::string(32, 'x').data(), 32);
            in += Raw(port, Hello(kProtocol, ("New" + std::to_string(i)).c_str()) + std::string(reinterpret_cast<const char*>(w.Frame()), w.Size()), false, 400)
                      .find("Joined") != std::string::npos;
        }
        Check(in == 10 && s.Said("Too many new players"), "one address can't make names without end");
    }
    {
        Running s(Keeping(home, port));
        for (int i = 0; i < 5; ++i) {
            Store t;
            Playing a(port, "Zelda", "guess", &t);
            Until([&] { return a.client.Now() == State::NeedsPassword; });
        }
        Store t;
        Playing a(port, "Zelda", "Triforce 1", &t);
        Check(Until([&] { return a.Shown("Too many wrong passwords"); }), "after five wrong ones it has to wait");
    }
    {
        Running s(Keeping(home));
        Playing a(s.server->Port(), "Impa", "x");
        Check(Until([&] { return a.client.Now() == State::Refused; }) && a.Shown("this mod can't do that"), "a mod without saves isn't let into such a server");
    }
    NotNow(home / "later");
}

// Refused, but not for good.
static void NotNow(const std::filesystem::path& home) {
    std::filesystem::create_directories(home);
    for (const bool keeps : {false, true}) {
        ServerSetup setup = Keeping(home);
        setup.allowClientSaves = !keeps;
        setup.mostPlayers = 1;
        Running s(setup);
        Cable cable(s.server->Port());
        Store store, other;
        Playing a(cable.port, "Zelda", keeps ? "Triforce 1" : "", &store);
        Until([&] { return a.client.Now() == State::Online && (!keeps || store.Look(&Store::ready)); });
        cable.pulled = true;
        Until([&] { return s.players == 0; });
        {
            Playing b(s.server->Port(), "Sidon", "x", &other);
            Until([&] { return b.client.Now() == State::Online; });
            Playing c(s.server->Port(), "Impa", "y", &other);
            Check(Until([&] { return c.client.Now() == State::Refused; }) && c.Shown("The server is full") && !c.Shown("Trying"),
                  keeps ? "at the join screen a full server doesn't ask for the password again" : "at the join screen one is told that the server is full");
            cable.pulled = false;
            Check(Until([&] { return a.Shown("The server is full\nTrying to get in again"); }), "whoever has lost their place to another is told, too");
            store.Write("option.sav", "waits");
            net::Sleep(500);
            std::lock_guard g(a.lock);
            Check(a.shown.find("full") == a.shown.rfind("full"), "once");
        }
        Check(Until([&] { return a.client.Now() == State::Online && (!keeps || store.Look(&Store::kept) == 1); }),
              keeps ? "and comes back when there is room, with the save that was waiting" : "and comes back when there is room");
        const uint32_t number = a.client.Number();
        Playing twice(s.server->Port(), "zelda", keeps ? "Triforce 1" : "", &other);
        Check(Until([&] { return a.client.Now() == State::Refused; }) && number && a.Shown("You have joined from somewhere else") &&
                  a.Shown(keeps ? "NOTHING IS SAVED ANY MORE" : "You are alone now"),
              "but not when they themself have come from elsewhere: then they know that it is over");
    }
    {
        Running s(Keeping(home));
        const uint16_t p = s.server->Port();
        const auto save = home / "players" / "zelda+" / "save";
        std::filesystem::rename(save, home / "aside");
        std::ofstream(save) << "no folder";
        {
            Store store;
            Playing a(p, "Zelda", "Triforce 1", &store);
            Check(Until([&] { return a.client.Now() == State::Refused; }) && a.Shown("can't be read") && !store.Look(&Store::ready) &&
                      s.Said("CAN'T READ the save of Zelda"),
                  "who has a save that can't be read isn't let in, and doesn't begin with nothing");
        }
        std::filesystem::remove(save);
        std::filesystem::rename(home / "aside", save);
        std::ofstream(save / "big.sav") << std::string(kMaxSaveFile + 1, 'x');
        SaveFiles f;
        const Accounts all(home / "players");
        Check(!all.Load("Zelda", f), "nor with a part of it");
        std::filesystem::remove(save / "big.sav");
        Check(all.Load("Zelda", f) && f.at("option.sav") == "waits" && all.Load("Nobody", f) && f.empty(), "then it is there again; a new player has none");
    }
    {
        Running s(Keeping(home));
        Cable cable(s.server->Port());
        cable.slow = true;    // the save takes a few seconds, and nothing from the server for 1500 ms means that it is gone
        Store store, other;
        Playing a(cable.port, "Impa", "y", &store, 1500), b(s.server->Port(), "Sidon", "x", &other);
        Until([&] { return a.client.Now() == State::Online && b.client.Now() == State::Online && store.Look(&Store::ready); });
        a.client.At(At("MainField", 1));
        Until([&] { return See(b.client, "Impa").place.x == 1; });
        store.Write("0/game_data.sav", std::string(3 << 19, 's'));
        const uint64_t from = net::Milliseconds();
        int seen = 0;
        float last = 1;
        for (float x = 2; !store.Look(&Store::kept) && net::Milliseconds() - from < 40000; ++x) {
            a.client.At(At("MainField", x));
            net::Sleep(100);
            const float now = See(b.client, "Impa").place.x;
            seen += now != last;
            last = now;
        }
        const uint64_t took = net::Milliseconds() - from;
        Check(!a.Shown("Connection lost"), "over a slow line nobody is taken for gone while a save is on its way");
        Check(store.Look(&Store::kept) == 1, "and it arrives, however long it takes");
        Check(took > 3000, "which was longer than that silence");
        if (took <= 3000 || took > 30000) printf("      it took %u ms\n", static_cast<unsigned>(took));
        Check(seen > 5, "and the others see the player move meanwhile");
    }
}

// ---- settings and plugins --------------------------------------------------

struct Strict final : Events {
    Server* server = nullptr;
    bool Joining(const std::string& player, const std::string&, std::string& why) override {
        why = "Not you";
        return player != "Ganon";
    }
    bool Moved(uint32_t, const Place& p) override { return p.x < 100; }
    bool Opened(uint32_t, const char* chest, const char*) override { return !strstr(chest, "_249226348"); }
    void Message(uint32_t n, const char* channel, const uint8_t* d, size_t size) override {
        server->Send(n, channel, (std::string(reinterpret_cast<const char*>(d), size) + "!").c_str(), size + 1);
    }
};
static void Addons(const std::filesystem::path& home, const char* plugins) {
    {
        std::ofstream(home / "a.cfg") << "\xEF\xBB\xBF# mine\r\nport = 5\r\n  Name =  A = b \r\nAllowClientSaves = maybe\r\n";
        Config c(home / "a.cfg");
        Check(c.Number("Port", 7, 1, 10) == 5 && c.Text("Name", "x") == "A = b", "settings are read, whatever their spaces and capitals");
        Check(c.Yes("AllowClientSaves", true) && c.Complaints().size() == 1, "a value that makes no sense is reported");
        std::ofstream(home / "wide.cfg") << "Name = \xEF\xBC\xA1\xEF\xBC\xA2\n\xEF\xBB\xBFOdd = 1\n";
        Check(Config(home / "wide.cfg").Text("Name", "x") == "\xEF\xBC\xA1\xEF\xBC\xA2", "letters from other scripts stay whole");
        c.Text("New", "1", "What it is\nfor");
        Config d(home / "a.cfg");
        std::ifstream in(home / "a.cfg");
        const std::string all(std::istreambuf_iterator<char>(in), {});
        Check(d.Text("New", "2") == "1" && all.find("# mine") != std::string::npos && all.find("# What it is\n# for\nNew = 1") != std::string::npos,
              "a missing one is added, the rest stays as it was");
    }
    {
        std::filesystem::create_directories(home / "plugins" / "Welcome");
        std::filesystem::copy_file(std::filesystem::path(plugins) / kWelcome, home / "plugins" / kWelcome);
        std::ofstream(home / "plugins" / kBroken) << "no program";
        std::ofstream(home / "plugins" / "Welcome" / "config.cfg") << "Greeting = Hey {player}, listen!\n";

        Running s(ServerSetup{.port = 0}, home / "plugins");
        Check(s.Said("plugin Welcome 1.0") && s.Said(kCantLoad), "a plugin is loaded, a broken one is reported");
        Playing a(s.server->Port(), "Navi");
        Check(Until([&] { return a.Shown("Hey Navi, listen!"); }), "it uses its own settings");
        {
            Playing b(s.server->Port(), "Tatl");
            Check(Until([&] { return a.Shown("Tatl has joined"); }) && !b.Shown("Tatl has joined"), "it tells the others who came");
        }
        Check(Until([&] { return a.Shown("Tatl has left"); }), "and who left");
        Config c(home / "plugins" / "Welcome" / "config.cfg");
        Check(c.Text("ToOthers", "?") == "{player} has joined", "its missing settings were added to its file");
    }
    {
        std::filesystem::create_directories(home / "more");
        std::filesystem::copy_file(std::filesystem::path(plugins) / kCommands, home / "more" / kCommands);
        Running s(ServerSetup{.port = 0}, home / "more");
        Playing a(s.server->Port(), "Navi");
        Until([&] { return a.Heard("rules"); });
        const auto ask = [&](const char* what, const std::string& with, const char* answer) {
            {
                std::lock_guard g(a.lock);
                a.addon.clear();
            }
            a.client.SendAddon(what, with.data(), with.size());
            return Until([&] {
                std::lock_guard g(a.lock);
                return !a.addon.empty();
            }) && a.addon == std::string(what) + ":" + answer;
        };
        Check(ask("warp", "5", "0"), "a plugin can't take somewhere who isn't in the world yet");
        a.client.At(At("MainField", 1));
        net::Sleep(200);
        Check(ask("warp", "77", "1") && Until([&] { return a.Heard("warp MainField 77;"); }), "but whoever is, on the map they are on");
        Check(ask("warp", "nan", "0") && ask("warp", "1e30", "0") && ask("warp_elsewhere", "5", "0") && a.Times("warp") == 1,
              "and learns that a place doesn't exist or is on another map");
        Check(ask("hour", "21.5", "21") && Until([&] { return a.Heard("time 21 1;"); }), "it sets the time and asks for it");
        Check(ask("weather", "2", "done") && Until([&] { return a.Heard("weather 255 2;"); }) && ask("weather", "-1", "done") &&
                  Until([&] { return a.Heard("weather 255 255;"); }),
              "makes it rain, and stop");
        Check(ask("rule_off", "PvP", "1") && Until([&] { return a.Heard("now 124;"); }) && ask("rule_off", "Nonsense", "0"), "changes a rule");
        Check(ask("board", "a\t1\nb", "done") && Until([&] { return a.Heard("board Title|a=1|b=;"); }) &&
                  ask("board", "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12", "done") &&
                  Until([&] { return a.Heard("|9=|10=;"); }), "shows a board with up to ten lines");
        Check(ask("count", "90", "done") && Until([&] { return a.Heard("count Hurry 90;"); }) && ask("count", "-5", "done") &&
                  Until([&] { return a.Heard("count Hurry 0;"); }), "and a countdown");
        Check(ask("give", "PutRupee_Gold", "1") && Until([&] { return a.Heard("give PutRupee_Gold;"); }) && ask("give", "Enemy_Ganon", "0") &&
                  ask("give", "", "0"),
              "gives what lies in chests, and nothing else");
        const bool unknown = ask("health", "", "-1/0/0");
        a.client.Health(7, 12);
        a.client.Down(true);
        Check(unknown && Until([&] { return ask("health", "", "7/12/1"); }), "knows how a player is");
        a.client.Gone("MainField_Enemy_Bokoblin_Junior_1234");
        a.client.Gone("MainField_Enemy_Bokoblin_Junior_1234");
        a.client.Gone("MainField_Barrel_99");
        a.client.Beaten(0);
        Check(Until([&] { return ask("happened", "", "Enemy_Bokoblin_Junior;beaten by 0;"); }), "hears of enemies, once each, and of who is beaten");
        Check(ask("moon", "", "1") && Until([&] { return a.Heard("moon 1;"); }), "and makes a blood moon");
        Check(ask("say", std::string(400, 'a'), "done") && a.Shown(std::string(255, 'a').c_str()) && !a.Shown(std::string(256, 'a').c_str()),
              "says what fits");
        a.client.SendAddon("kick", "Enough", 6);
        Check(Until([&] { return a.client.Now() == State::Refused; }) && a.Shown("Enough"), "and sends someone away");
    }
    {
        Strict strict;
        ServerSetup setup;
        setup.port = 0;
        Running s(setup, {}, &strict);
        strict.server = s.server.get();
        const uint16_t p = s.server->Port();
        Playing bad(p, "Ganon"), a(p, "Navi"), b(p, "Tatl");
        Check(Until([&] { return bad.client.Now() == State::Refused; }) && bad.Shown("Not you"), "a plugin can keep players out");
        Until([&] { return See(b.client, "Navi").number && a.client.Now() == State::Online; });
        a.client.At(At("MainField", 200));
        net::Sleep(200);
        Check(!See(b.client, "Navi").placed, "and hide a move");
        a.client.At(At("MainField", 50));
        Check(Until([&] { return See(b.client, "Navi").place.x == 50; }), "while others pass");
        a.client.At(At("MainField", 201));
        Check(Until([&] { return !See(b.client, "Navi").placed; }), "whoever is hidden after they were seen is gone for the others");
        b.client.At(At("MainField", 60));
        b.client.WarpTo(a.client.Number());
        Check(Until([&] { return b.Shown("Nobody knows where Navi is") && See(a.client, "Tatl").place.x == 60; }),
              "nobody can go to them, but they see the others");
        a.client.At(At("MainField", 51));
        Check(Until([&] { return See(b.client, "Navi").place.x == 51; }), "until they may be seen again");
        a.client.SendAddon("rando", "hi", 2);
        Check(Until([&] {
                  std::lock_guard g(a.lock);
                  return a.addon == "rando:hi!";
              }),
              "messages of addons go both ways");
        a.client.Opened("MainField_TBox_Field_Stone_249226348", "Item_Ore_E");
        a.client.Opened("MainField_TBox_Field_Stone_257076453", "Item_Ore_E");
        Check(Until([&] { return b.Got("Stone_257076453="); }) && !b.Got("Stone_249226348="), "a plugin can keep a chest from being shared");
    }
}

static void Joining() {
    {
        Running s;
        Playing a(s.server->Port(), "Zelda"), b(s.server->Port(), "Sidon");
        Check(Until([&] { return a.client.Pongs() >= 3 && b.client.Pongs() >= 3; }), "two players join and get answers");
        Check(s.players == 2 && a.client.Number() != b.client.Number(), "they have different numbers");
        Check(s.Said("Zelda joined") && s.Said("Zelda knocks from 127.0.0.1 with Test 1"), "the server says who came, and with what");
    }
    {
        Running s;
        const uint16_t p = s.server->Port();
        Check(Raw(p, Hello(kProtocol), true, 300).find("as Raw") != std::string::npos, "a hello that comes byte by byte");
        const std::string old = Raw(p, Hello(kProtocol - 1)), newer = Raw(p, Hello(kProtocol + 1));
        Check(old.find("Your mod is older") != std::string::npos && Gone(old), "an older mod is told so and sent away");
        Check(newer.find("This server is older") != std::string::npos && Gone(newer), "a newer mod is told so and sent away");
        Check(Gone(Raw(p, "GET / HTTP/1.1\r\nHost: x\r\n\r\n")), "a web browser is sent away");
        Check(Gone(Raw(p, std::string(5000, '\xff'))) && Gone(Raw(p, std::string("\0\0", 2))), "nonsense is sent away");
        Check(Gone(Raw(p, Bytes(Kind::Ping, 1))), "a ping before the hello is sent away");
        // Two bytes long, a Ping, and only one of the four of its number.
        Check(Gone(Raw(p, Hello(kProtocol) + std::string("\x02\x00\x04\x01", 4))), "a ping that is too short is sent away");
        const std::string many = Raw(p, Hello(kProtocol) + Bytes(Kind::Ping, 7) + Bytes(Kind::Ping, 8), false, 300);
        Check(many.find(Bytes(Kind::Pong, 8)) != std::string::npos, "several messages in one piece");
        Playing after(p, "Impa");
        Check(Until([&] { return after.client.Pongs() >= 2; }), "after all that it still works");
    }
    {
        Running s(0, 200, 400);
        Check(Gone(Raw(s.server->Port(), "")) && s.Said("took too long to get in"), "who says nothing is sent away");
        Check(Gone(Raw(s.server->Port(), Hello(kProtocol))) && s.Said("has gone silent"), "who falls silent is sent away");
    }
    {
        Running s(0, 10000, 30000, 1);
        Playing a(s.server->Port(), "One");
        Until([&] { return s.players == 1; });
        const std::string full = Raw(s.server->Port(), Hello(kProtocol));
        Check(full.find("The server is full") != std::string::npos && Gone(full) && a.client.Now() == State::Online, "a full server takes no more");
    }
    {
        auto s = std::make_unique<Running>();
        const uint16_t p = s->server->Port();
        Playing a(p, "Mipha");
        Until([&] { return a.client.Pongs() >= 1; });
        s.reset();
        Check(Until([&] { return a.client.Now() != State::Online; }), "the client notices that the server is gone");
        net::Sleep(1200);
        {
            std::lock_guard g(a.lock);
            const size_t first = a.shown.find("Connection lost");
            Check(first != std::string::npos && a.shown.find("Connection lost", first + 1) == std::string::npos, "and says so once, however often it tries");
        }
        const uint32_t before = a.client.Pongs();
        s = std::make_unique<Running>(p);
        Check(Until([&] { return a.client.Pongs() > before; }), "and comes back when the server does");
    }
}

int main(int argc, char** argv) {    // net_test <part> <folder with the plugins>
    if (argc < 3) return 2;
    setvbuf(stdout, nullptr, _IONBF, 0);                   // so that nothing is missing after a crash
    net::Start();
    const std::string part = argv[1];
    const std::filesystem::path home =
        std::filesystem::temp_directory_path() / (std::u8string(u8"mp_test_ゼルダ_") + std::filesystem::path(std::to_string(GetCurrentProcessId())).u8string());
    std::filesystem::create_directories(home);
    if (part == "messages") {
        Messages();
        Helpers();
        Hashes();
    } else if (part == "joining") Joining();
    else if (part == "world") World();
    else if (part == "links") Links();
    else if (part == "chests") { Chests(home); FoundThings(home); }
    else if (part == "things") Things();
    else if (part == "lost") {
        Lost();
        WhileNobodyLooks();
    } else if (part == "fights") Fights();
    else if (part == "together") {
        Names();
        LiesThere();
        HelpingUp();
        BloodMoon();
        WeatherHere();
        TimeAndWeather();
    } else if (part == "game") { Game(home, argv[2]); Hunt(home, argv[2]); }
    else if (part == "saves") { Saves(home); SecondLogin(home); NewAccount(home); }
    else if (part == "addons") Addons(home, argv[2]);
    else return 2;
    std::filesystem::remove_all(home);
    return g_Fails != 0;
}
