// Windows only so far. Another system needs other names for the calls marked "winsock".
#include "server.hpp"
#include <algorithm>
#include <chrono>
#include <winsock2.h>
#include <ws2tcpip.h>

namespace mp {
namespace {

constexpr size_t kMostWaiting = 1024 * 1024;               // of a player who doesn't read
constexpr size_t kSaveAhead = 128 * 1024;                  // of a save, on its way to a player
constexpr size_t kMostSaved = 16 * 1024 * 1024;            // of one player, in one go
constexpr int kMostWrong = 5;                              // passwords from one address; then it has to wait
constexpr uint64_t kWrongMs = 60000;

uint64_t Now() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool SameName(const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) == 0; }

}  // namespace

struct Server::Peer {
    SOCKET socket;
    std::string from, player;
    uint32_t number = 0;                                   // 0: isn't in yet
    enum { kHello, kPassword, kIn } step = kHello;
    Account account{};                                     // while it logs in
    bool known = false;
    uint8_t nonce[kNonce] = {};
    bool placed = false;
    Place place{};
    SaveFiles toSend, arriving;
    std::string file;                                      // of `arriving`, the one that is coming
    size_t sent = 0, fileSize = 0, arrived = 0;
    uint32_t files = 0;                                    // sent
    bool sending = false;
    uint64_t since, heard;
    Inbox in;
    std::string out;                                       // not sent yet
    bool leaving = false;                                  // hang up once `out` is empty
    ~Peer() { closesocket(socket); }
};

Server::Server(ServerSetup setup) : m_Setup(std::move(setup)), m_Accounts(m_Setup.players), m_Listener(INVALID_SOCKET) {
    WSADATA d;                                             // winsock
    WSAStartup(MAKEWORD(2, 2), &d);
}

Server::~Server() {
    m_Peers.clear();
    if (m_Listener != INVALID_SOCKET) closesocket(m_Listener);
    WSACleanup();
}

std::vector<uint32_t> Server::Numbers() const {
    std::vector<uint32_t> all;
    for (const auto& p : m_Peers) if (p && p->number && !p->leaving) all.push_back(p->number);
    return all;
}

Server::Peer* Server::Find(uint32_t number) const {
    for (const auto& p : m_Peers) if (p && number && p->number == number) return p.get();
    return nullptr;
}
const std::string* Server::NameOf(uint32_t n) const { const Peer* p = Find(n); return p ? &p->player : nullptr; }
const Place* Server::PlaceOf(uint32_t n) const { const Peer* p = Find(n); return p && p->placed ? &p->place : nullptr; }

void Server::Say(uint32_t player, const std::string& text) {
    Writer m(Kind::Say);
    m.Text(text.c_str());
    SendAll(player, m);
}

void Server::Kick(uint32_t player, const std::string& why) { if (Peer* p = Find(player); p && !p->leaving) Refuse(*p, why); }

void Server::Send(uint32_t player, const char* channel, const void* data, size_t size) {
    Writer m(Kind::Addon);
    m.Text(channel).Bytes(data, size);
    if (m.Ok()) SendAll(player, m);
    else m_Setup.say(std::string("a message for ") + channel + " is too long and was not sent");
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
        if (m_Peers.size() >= m_Setup.mostPlayers + 16) { closesocket(s); continue; }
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
    for (const auto& p : m_Peers) if (p->sending) MoreOfTheSave(*p);
    std::vector<WSAPOLLFD> all{{static_cast<SOCKET>(m_Listener), POLLIN, 0}};
    for (const auto& p : m_Peers) all.push_back({p->socket, static_cast<SHORT>(p->out.empty() ? POLLIN : POLLIN | POLLOUT), 0});
    if (WSAPoll(all.data(), static_cast<ULONG>(all.size()), waitMs) < 0) return;
    for (size_t i = 0; i + 1 < all.size(); ++i) {          // the time is asked anew each time: `heard` may be later than the start of this
        Peer& p = *m_Peers[i];
        const SHORT what = all[i + 1].revents;
        const char* why = nullptr;
        if ((what & (POLLIN | POLLHUP | POLLERR)) && !Read(p)) why = "left";
        else if (!Flush(p)) why = "left";
        else if (p.leaving && p.out.empty()) why = "sent away";
        else if (!p.number && Now() - p.since > m_Setup.helloMs) why = "took too long to get in";
        else if (Now() - p.heard > m_Setup.silenceMs) why = "has gone silent";
        if (!why) continue;
        m_Setup.say((p.number ? "#" + std::to_string(p.number) + " " + p.player : p.from) + " " + why);
        if (p.number) {
            m_Events->Left(p.number);                      // while its name can still be asked for
            Writer m(Kind::Left);
            m.U32(p.number);
            SendAll(0, m, &p);
        }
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

bool Server::Refuse(Peer& p, const std::string& why) {
    Writer m(Kind::Refused);
    m.Text(why.c_str());
    p.sending = false;
    Send(p, m);
    p.leaving = true;
    m_Setup.say((p.player.empty() ? p.from : p.player + " (" + p.from + ")") + " sent away: " + why);
    return true;
}

bool Server::Take(Peer& p, Kind kind, Reader fields) {
    if (p.step == Peer::kHello) return TakeHello(p, kind, fields);
    if (p.step == Peer::kPassword) return TakeLogin(p, kind, fields);
    switch (kind) {
        case Kind::Ping: {
            const uint32_t number = fields.U32();
            if (!fields.Done()) return false;
            Writer m(Kind::Pong);
            m.U32(number);
            Send(p, m);
            return true;
        }
        case Kind::Here: {
            Place at{};
            if (!fields.Where(at) || !fields.Done()) return false;
            if (!m_Events->Moved(p.number, at) || p.leaving) return true;
            p.place = at;
            p.placed = true;
            Writer m(Kind::There);
            m.U32(p.number).Where(at);
            SendAll(0, m, &p);
            return true;
        }
        case Kind::Addon: {
            char channel[kMaxText + 1];
            fields.Text(channel);
            size_t n;
            const uint8_t* data = fields.Rest(n);
            if (!fields.Ok()) return false;
            m_Events->Message(p.number, channel, data, n);
            return true;
        }
        case Kind::SaveFile: case Kind::SaveData: case Kind::SaveEnd: return TakeSave(p, kind, fields);
        default: return false;
    }
}

bool Server::TakeHello(Peer& p, Kind kind, Reader& fields) {
    if (kind != Kind::Hello || fields.U32() != kMagic) return false;
    const uint16_t protocol = fields.U16();                // these three never change place, so that this answer always works
    if (!fields.Ok()) return false;
    if (protocol != kProtocol)
        return Refuse(p, protocol < kProtocol ? "Your mod is older than this server. Please update it." : "This server is older than your mod. It has to be updated.");
    char project[kMaxText + 1], player[kMaxText + 1];
    fields.Text(project);
    fields.Text(player);
    if (!fields.Done()) return false;
    if (!GoodName(player)) return Refuse(p, "A name has 1 to 16 letters, digits, _ or -");
    p.player = player;
    m_Setup.say(p.player + " knocks from " + p.from + " with " + project);
    if (m_Setup.allowClientSaves) return LetIn(p);
    if (const auto w = m_Wrong.find(p.from); w != m_Wrong.end()) {
        if (Now() - w->second.last > kWrongMs) m_Wrong.erase(w);
        else if (w->second.times >= kMostWrong) return Refuse(p, "Too many wrong passwords. Wait a minute.");
    }
    p.known = m_Accounts.Find(p.player, p.account);
    if (!p.known) { Accounts::Random(p.account.salt, kSalt); p.account.rounds = kRounds; }
    Accounts::Random(p.nonce, kNonce);
    p.step = Peer::kPassword;
    Writer m(Kind::AskPassword);
    m.U8(p.known).Bytes(p.account.salt, kSalt).U32(p.account.rounds).Bytes(p.nonce, kNonce);
    Send(p, m);
    return true;
}

bool Server::TakeLogin(Peer& p, Kind kind, Reader& fields) {
    if (kind == Kind::Register && !p.known) {
        fields.Bytes(p.account.stored.b, 32);
        if (!fields.Done()) return false;
        if (!m_Accounts.Add(p.player, p.account)) return Refuse(p, "This name can't be used. Ask the server's owner.");
        m_Setup.say(p.player + " is new here");
        return LetIn(p);
    }
    if (kind != Kind::Login || !p.known) return false;
    uint8_t client[kNonce];
    Digest proof;
    fields.Bytes(client, kNonce);
    fields.Bytes(proof.b, 32);
    if (!fields.Done()) return false;
    if (Proves(proof, p.account.stored, p.player.c_str(), p.nonce, client)) { m_Wrong.erase(p.from); return LetIn(p); }
    if (m_Wrong.size() > 10000) m_Wrong.clear();
    Wrong& w = m_Wrong[p.from];
    ++w.times;
    w.last = Now();
    return Refuse(p, "Wrong password for " + p.player);
}

bool Server::LetIn(Peer& p) {
    // The same player again: the old connection may be dead without the server knowing. With a password it is surely them.
    for (const auto& other : m_Peers) {
        if (!other || !other->number || other->leaving || !SameName(other->player, p.player)) continue;
        if (m_Setup.allowClientSaves && other->from != p.from) return Refuse(p, "Someone here is already called " + p.player);
        Refuse(*other, "You have joined from somewhere else");
    }
    if (Players() >= m_Setup.mostPlayers) return Refuse(p, "The server is full");
    std::string why = "The server doesn't let you in";
    if (!m_Events->Joining(p.player, p.from, why)) return Refuse(p, why);

    p.number = m_NextNumber++;
    p.step = Peer::kIn;
    Writer welcome(Kind::Welcome);
    welcome.U32(p.number).U8(m_Setup.allowClientSaves).Text(m_Setup.name.c_str()).Text(("Joined " + m_Setup.name + " as " + p.player).c_str());
    Send(p, welcome);
    if (!m_Setup.allowClientSaves) { p.toSend = m_Accounts.Load(p.player); p.sending = true; }
    Writer joined(Kind::Joined);
    joined.U32(p.number).Text(p.player.c_str());
    SendAll(0, joined, &p);
    for (const auto& other : m_Peers) {
        if (!other || !other->number || other->leaving || other.get() == &p) continue;
        Writer m(Kind::Joined);
        m.U32(other->number).Text(other->player.c_str());
        Send(p, m);
        if (!other->placed) continue;
        Writer there(Kind::There);
        there.U32(other->number).Where(other->place);
        Send(p, there);
    }
    m_Setup.say("#" + std::to_string(p.number) + " " + p.player + " joined");
    m_Events->Joined(p.number);
    return true;
}

// A file is only taken while it is asked for, so that a slow player costs no more than one save in memory.
void Server::MoreOfTheSave(Peer& p) {
    while (p.out.size() < kSaveAhead) {
        if (p.toSend.empty()) {
            Writer m(Kind::SaveEnd);
            m.U32(p.files);
            Send(p, m);
            p.sending = false;
            return;
        }
        const auto& [name, content] = *p.toSend.begin();
        if (p.sent == 0) {
            Writer m(Kind::SaveFile);
            m.Text(name.c_str()).U32(static_cast<uint32_t>(content.size()));
            Send(p, m);
            ++p.files;
        }
        const size_t n = std::min(kChunk, content.size() - p.sent);
        if (n) {
            Writer m(Kind::SaveData);
            m.Bytes(content.data() + p.sent, n);
            Send(p, m);
            p.sent += n;
        }
        if (p.sent == content.size()) { p.toSend.erase(p.toSend.begin()); p.sent = 0; }
    }
}

bool Server::TakeSave(Peer& p, Kind kind, Reader& fields) {
    if (m_Setup.allowClientSaves) return false;
    const bool whole = p.file.empty() || p.arriving[p.file].size() == p.fileSize;
    if (kind == Kind::SaveFile) {
        char name[kMaxText + 1];
        fields.Text(name);
        const uint32_t size = fields.U32();
        if (!fields.Done() || !whole || !GoodSaveName(name) || size > kMaxSaveFile || p.arriving.contains(name) || p.arriving.size() >= kMaxSaveFiles || p.arrived + size > kMostSaved)
            return false;
        p.arrived += size;
        p.file = name;
        p.fileSize = size;
        p.arriving[p.file];
        return true;
    }
    if (kind == Kind::SaveData) {
        size_t n;
        const uint8_t* data = fields.Rest(n);
        if (p.file.empty() || n > p.fileSize - p.arriving[p.file].size()) return false;
        p.arriving[p.file].append(reinterpret_cast<const char*>(data), n);
        return true;
    }
    if (fields.U32() != p.arriving.size() || !fields.Done() || !whole) return false;
    const SaveFiles files = std::move(p.arriving);
    p.arriving.clear();
    p.file.clear();
    p.fileSize = p.arrived = 0;
    bool wanted = true;
    for (const auto& [name, content] : files) wanted = wanted && m_Events->Saving(p.number, name, content);
    if (p.leaving) return true;
    if (!wanted) m_Setup.say(p.player + "'s save was turned down by a plugin");
    else if (!m_Accounts.Keep(p.player, files)) { m_Setup.say("CAN'T WRITE the save of " + p.player + ". Is the disk full?"); Say(p.number, "The server couldn't keep your save!"); return true; }
    else m_Setup.say(p.player + " saved, " + std::to_string(files.size()) + " files");
    Writer m(Kind::SaveKept);
    Send(p, m);
    return true;
}

void Server::SendAll(uint32_t to, Writer& message, const Peer* except) {
    for (const auto& p : m_Peers) if (p && p->number && !p->leaving && p.get() != except && (!to || p->number == to)) Send(*p, message);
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
