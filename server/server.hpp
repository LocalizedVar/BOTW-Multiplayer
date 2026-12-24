#pragma once
// The server without its window: the tests run it, too. One thread; call Step() again and again.
//
// Whatever arrives is untrusted: anyone who can reach the port can send anything.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "../shared/protocol.hpp"

namespace mp {

struct ServerSetup {
    std::string address = "127.0.0.1";                     // only this PC. "0.0.0.0": everyone who can reach it
    uint16_t port = kDefaultPort;                          // 0: any free one, see Port()
    size_t mostConnections = 64;
    unsigned helloMs = 10000, silenceMs = 30000;           // time to say hello, and to say anything afterwards
    std::function<void(const std::string&)> say = [](const std::string&) {};
};

class Server {
public:
    explicit Server(ServerSetup setup);
    ~Server();
    Server(const Server&) = delete;
    bool Start(std::string& why);
    void Step(int waitMs);                                 // waits at most that long for something to do
    uint16_t Port() const { return m_Port; }
    size_t Players() const;                                // those who have said hello

private:
    struct Peer;
    void Accept();
    bool Read(Peer& p);                                    // false: hang up
    bool Take(Peer& p, Kind kind, Reader fields);
    void Send(Peer& p, Writer& message);
    bool Flush(Peer& p);
    bool Refuse(Peer& p, const char* why);

    ServerSetup m_Setup;
    uintptr_t m_Listener;
    uint16_t m_Port = 0;
    uint32_t m_NextNumber = 1;
    std::vector<std::unique_ptr<Peer>> m_Peers;
};

}  // namespace mp
