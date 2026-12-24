// Windows only so far. Another system needs other names for the calls marked "winsock".
#include "server.hpp"
#include <algorithm>
#include <chrono>
#include <winsock2.h>
#include <ws2tcpip.h>

namespace mp {
namespace {

constexpr size_t kMostWaiting = 256 * 1024;                // of a player who doesn't read

uint64_t Now() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

}  // namespace

struct Server::Peer {
    SOCKET socket;
    std::string from, player;
    uint32_t number = 0;                                   // 0: hasn't said hello
    uint64_t since, heard;
    Inbox in;
    std::string out;                                       // not sent yet
    bool leaving = false;                                  // hang up once `out` is empty
    ~Peer() { closesocket(socket); }
};

Server::Server(ServerSetup setup) : m_Setup(std::move(setup)), m_Listener(INVALID_SOCKET) {
    WSADATA d;                                             // winsock
    WSAStartup(MAKEWORD(2, 2), &d);
}

Server::~Server() {
    m_Peers.clear();
    if (m_Listener != INVALID_SOCKET) closesocket(m_Listener);
    WSACleanup();
}

size_t Server::Players() const {
    return static_cast<size_t>(std::count_if(m_Peers.begin(), m_Peers.end(), [](const auto& p) { return p->number != 0; }));
}

bool Server::Start(std::string& why) {
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_port = htons(m_Setup.port);
    if (inet_pton(AF_INET, m_Setup.address.c_str(), &at.sin_addr) != 1) { why = "'" + m_Setup.address + "' is no address"; return false; }
    m_Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const BOOL yes = 1;                                    // or another program could take the same port
    setsockopt(m_Listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&yes), sizeof(yes));
    if (m_Listener == INVALID_SOCKET || bind(m_Listener, reinterpret_cast<sockaddr*>(&at), sizeof(at)) || listen(m_Listener, 16)) {
        const int e = WSAGetLastError();
        why = "port " + std::to_string(m_Setup.port) + (e == WSAEADDRINUSE || e == WSAEACCES ? " is taken" : " can't be opened, error " + std::to_string(e));
        return false;
    }
    u_long on = 1;
    ioctlsocket(m_Listener, FIONBIO, &on);
    int size = sizeof(at);
    getsockname(m_Listener, reinterpret_cast<sockaddr*>(&at), &size);
    m_Port = ntohs(at.sin_port);
    return true;
}

void Server::Accept() {
    for (;;) {
        sockaddr_in from{};
        int size = sizeof(from);
        const SOCKET s = accept(m_Listener, reinterpret_cast<sockaddr*>(&from), &size);
        if (s == INVALID_SOCKET) return;
        if (m_Peers.size() >= m_Setup.mostConnections) { closesocket(s); continue; }
        u_long on = 1;
        ioctlsocket(s, FIONBIO, &on);
        const BOOL yes = 1;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof(yes));
        char text[64] = "?";
        inet_ntop(AF_INET, &from.sin_addr, text, sizeof(text));
        auto p = std::make_unique<Peer>();
        p->socket = s;
        p->from = text;
        p->since = p->heard = Now();
        m_Peers.push_back(std::move(p));
    }
}

void Server::Step(int waitMs) {
    std::vector<WSAPOLLFD> all{{static_cast<SOCKET>(m_Listener), POLLIN, 0}};
    for (const auto& p : m_Peers) all.push_back({p->socket, static_cast<SHORT>(p->out.empty() ? POLLIN : POLLIN | POLLOUT), 0});
    if (WSAPoll(all.data(), static_cast<ULONG>(all.size()), waitMs) < 0) return;
    const uint64_t now = Now();
    for (size_t i = 0; i + 1 < all.size(); ++i) {
        Peer& p = *m_Peers[i];
        const SHORT what = all[i + 1].revents;
        const char* why = nullptr;
        if ((what & (POLLIN | POLLHUP | POLLERR)) && !Read(p)) why = "left";
        else if (!Flush(p)) why = "left";
        else if (p.leaving && p.out.empty()) why = "sent away";
        else if (!p.number && now - p.since > m_Setup.helloMs) why = "said no hello";
        else if (now - p.heard > m_Setup.silenceMs) why = "has gone silent";
        if (!why) continue;
        m_Setup.say((p.number ? "#" + std::to_string(p.number) + " " + p.player : p.from) + " " + why);
        m_Peers[i].reset();
    }
    std::erase(m_Peers, nullptr);
    if (all[0].revents) Accept();                          // last: `all` and `m_Peers` belong together above
}

bool Server::Read(Peer& p) {
    const int n = recv(p.socket, reinterpret_cast<char*>(p.in.Room()), static_cast<int>(p.in.RoomSize()), 0);
    if (n < 0 && WSAGetLastError() == WSAEWOULDBLOCK) return true;
    if (n <= 0) return false;
    if (p.leaving) return true;                            // nothing it says counts any more
    p.heard = Now();
    p.in.Added(static_cast<size_t>(n));
    Kind kind; const uint8_t* fields; size_t size;
    while (!p.leaving && p.in.Next(kind, fields, size))
        if (!Take(p, kind, Reader(fields, size))) return false;
    if (p.leaving) p.in.Clear();
    return !p.in.Broken();
}

bool Server::Refuse(Peer& p, const char* why) {
    Writer m(Kind::Refused);
    m.Text(why);
    Send(p, m);
    p.leaving = true;
    m_Setup.say(p.from + " refused: " + why);
    return true;
}

bool Server::Take(Peer& p, Kind kind, Reader fields) {
    if (!p.number) {                                       // the first word has to be Hello
        if (kind != Kind::Hello || fields.U32() != kMagic) return false;
        const uint16_t protocol = fields.U16();            // these three never change place, so that this answer always works
        if (!fields.Ok()) return false;
        if (protocol != kProtocol)
            return Refuse(p, protocol < kProtocol ? "Your mod is older than this server. Please update it." : "This server is older than your mod. It has to be updated.");
        char project[kMaxText + 1], player[kMaxText + 1];
        fields.Text(project);
        fields.Text(player);
        if (!fields.Done()) return false;
        p.number = m_NextNumber++;
        p.player = player;
        m_Setup.say("#" + std::to_string(p.number) + " " + p.player + " joined from " + p.from + " with " + project);
        Writer m(Kind::Welcome);
        m.U32(p.number).Text(("Hello " + p.player.substr(0, 32) + ", you are player " + std::to_string(p.number)).c_str());
        Send(p, m);
        return true;
    }
    switch (kind) {
        case Kind::Ping: {
            const uint32_t number = fields.U32();
            if (!fields.Done()) return false;
            Writer m(Kind::Pong);
            m.U32(number);
            Send(p, m);
            return true;
        }
        default: return false;
    }
}

void Server::Send(Peer& p, Writer& message) {
    const uint8_t* frame = message.Frame();
    p.out.append(reinterpret_cast<const char*>(frame), message.Size());
}

bool Server::Flush(Peer& p) {
    while (!p.out.empty()) {
        const int n = send(p.socket, p.out.data(), static_cast<int>(p.out.size()), 0);
        if (n < 0 && WSAGetLastError() == WSAEWOULDBLOCK) break;
        if (n <= 0) return false;
        p.out.erase(0, static_cast<size_t>(n));
    }
    return p.out.size() <= kMostWaiting;
}

}  // namespace mp
