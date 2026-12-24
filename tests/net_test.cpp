// The real client against the real server, on this PC. Every part uses a port of its own.
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "../client/client.hpp"
#include "../server/server.hpp"

using namespace mp;
namespace net = mp::network;

static int g_Fails = 0;
static void Check(bool ok, const char* what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++g_Fails; }

struct Running {                                           // a server on its own thread
    std::unique_ptr<Server> server;
    std::atomic<bool> stop{false};
    std::atomic<size_t> players{0};
    std::mutex lock; std::string log;
    std::thread thread;
    explicit Running(uint16_t port = 0, unsigned helloMs = 10000, unsigned silenceMs = 30000, size_t most = 64) {
        ServerSetup s;
        s.port = port; s.helloMs = helloMs; s.silenceMs = silenceMs; s.mostConnections = most;
        s.say = [this](const std::string& l) { std::lock_guard g(lock); log += l + "\n"; };
        server = std::make_unique<Server>(s);
        std::string why;
        if (!server->Start(why)) { printf("FAIL  server: %s\n", why.c_str()); ++g_Fails; }
        thread = std::thread([this] { while (!stop) { server->Step(20); players = server->Players(); } });
    }
    ~Running() { stop = true; thread.join(); }
    bool Said(const char* what) { std::lock_guard g(lock); return log.find(what) != std::string::npos; }
};

struct Playing {                                           // a client on its own thread
    Client client;
    std::thread thread;
    Playing(uint16_t port, const char* name) {
        client.setup.port = port;
        strcpy_s(client.setup.project, "Test 1");
        strcpy_s(client.setup.player, name);
        client.setup.pingMs = 50; client.setup.firstRetryMs = 50; client.setup.lastRetryMs = 200; client.setup.silenceMs = 600;
        thread = std::thread([this] { client.Run(); });
    }
    ~Playing() { client.Stop(); thread.join(); }
};

template <class F> static bool Until(F f, int ms = 5000) {
    for (int i = 0; i < ms / 10; ++i) { if (f()) return true; net::Sleep(10); }
    return f();
}

static std::string Raw(uint16_t port, const std::string& bytes, bool slowly = false, int waitMs = 1500) {   // what comes back until the server hangs up
    const int c = net::Open("127.0.0.1", port);
    std::string back;
    if (c < 0) return "no connection";
    if (slowly) for (char b : bytes) { net::Send(c, &b, 1); net::Sleep(2); }
    else net::Send(c, bytes.data(), bytes.size());
    const uint64_t end = net::Milliseconds() + waitMs;
    while (net::Milliseconds() < end) {
        char b[512];
        const int n = net::Receive(c, b, sizeof(b), 50);
        if (n < 0) { back += "|gone"; break; }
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
    Check(w.Size() == sizeof(want) - 1 + 1 && f[0] == sizeof(want) - 2 && !memcmp(f + 1, want + 1, sizeof(want) - 1), "the bytes of a message are as written down");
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
}

int main() {
    net::Start();
    Messages();
    {
        Running s;
        Playing a(s.server->Port(), "Zelda"), b(s.server->Port(), "Sidon");
        Check(Until([&] { return a.client.Pongs() >= 3 && b.client.Pongs() >= 3; }), "two players join and get answers");
        Check(s.players == 2 && a.client.Number() != b.client.Number(), "they have different numbers");
        Check(s.Said("Zelda joined") && s.Said("with Test 1"), "the server says who came, and with what");
    }
    {
        Running s;
        const uint16_t p = s.server->Port();
        Check(Raw(p, Hello(kProtocol), true, 300).find("Hello Raw") != std::string::npos, "a hello that comes byte by byte");
        const std::string old = Raw(p, Hello(kProtocol - 1)), newer = Raw(p, Hello(kProtocol + 1));
        Check(old.find("Your mod is older") != std::string::npos && Gone(old), "an older mod is told so and sent away");
        Check(newer.find("This server is older") != std::string::npos && Gone(newer), "a newer mod is told so and sent away");
        Check(Gone(Raw(p, "GET / HTTP/1.1\r\nHost: x\r\n\r\n")), "a web browser is sent away");
        Check(Gone(Raw(p, std::string(5000, '\xff'))) && Gone(Raw(p, std::string("\0\0", 2))), "nonsense is sent away");
        Check(Gone(Raw(p, std::string("\x05\x00\x04\x01\x00\x00\x00", 7))), "a ping before the hello is sent away");
        Check(Gone(Raw(p, Hello(kProtocol) + std::string("\x02\x00\x04\x01", 4))), "a ping that is too short is sent away");
        const std::string many = Raw(p, Hello(kProtocol) + std::string("\x05\x00\x04\x07\x00\x00\x00\x05\x00\x04\x08\x00\x00\x00", 14), false, 300);
        Check(many.find(std::string("\x05\x00\x05\x08\x00\x00\x00", 7)) != std::string::npos, "several messages in one piece");
        Playing after(p, "Impa");
        Check(Until([&] { return after.client.Pongs() >= 2; }), "after all that it still works");
    }
    {
        Running s(0, 200, 400);
        Check(Gone(Raw(s.server->Port(), "")) && s.Said("said no hello"), "who says nothing is sent away");
        Check(Gone(Raw(s.server->Port(), Hello(kProtocol))) && s.Said("has gone silent"), "who falls silent is sent away");
    }
    {
        Running s(0, 10000, 30000, 1);
        Playing a(s.server->Port(), "One");
        Until([&] { return s.players == 1; });
        Check(Gone(Raw(s.server->Port(), Hello(kProtocol))) && a.client.Now() == State::Online, "a full server takes no more");
    }
    {
        auto s = std::make_unique<Running>();
        const uint16_t p = s->server->Port();
        Playing a(p, "Mipha");
        Until([&] { return a.client.Pongs() >= 1; });
        s.reset();
        Check(Until([&] { return a.client.Now() != State::Online; }), "the client notices that the server is gone");
        net::Sleep(300);
        const uint32_t before = a.client.Pongs();
        s = std::make_unique<Running>(p);
        Check(Until([&] { return a.client.Pongs() > before; }), "and comes back when the server does");
    }
    printf(g_Fails ? "%d FAILED\n" : "ALL OK\n", g_Fails);
    return g_Fails != 0;
}
