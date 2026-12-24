#pragma once
// Stays connected to a server. Run() belongs on a thread of its own; it returns only after Stop().
//
// If the server can't be reached or goes away, it tries again after 1, 2, 4, 8 and then every 15 seconds.
#include <atomic>
#include "network.hpp"
#include "../shared/protocol.hpp"

namespace mp {

enum class State : uint32_t { Offline, Connecting, Online, Refused };

class Client {
public:
    struct Setup {
        char address[64] = "127.0.0.1";
        uint16_t port = kDefaultPort;
        char project[32] = "";                             // which mod, with its version
        char player[32] = "Link";
        void (*say)(const char* line) = nullptr;           // for a log; called on the client's thread
        unsigned pingMs = 5000, silenceMs = 15000;         // no word from the server for that long: gone
        unsigned firstRetryMs = 1000, lastRetryMs = 15000;
    };
    Setup setup;

    void Run();
    void Stop() { m_Stop = true; }

    // From any thread.
    State Now() const { return m_State; }
    uint32_t Number() const { return m_Number; }      // the player's number on the server
    uint32_t RoundTripMs() const { return m_RoundTrip; }
    uint32_t Pongs() const { return m_Pongs; }

private:
    void Say(const char* line) { if (setup.say) setup.say(line); }
    bool Talk(int connection);                             // until it ends. True if the server had let us in
    bool Take(Kind kind, Reader fields);
    void Wait(unsigned ms);

    Inbox m_In;
    std::atomic<bool> m_Stop{false};
    std::atomic<State> m_State{State::Offline};
    std::atomic<uint32_t> m_Number{0}, m_RoundTrip{0}, m_Pongs{0};
    uint32_t m_PingNumber = 0;
    uint64_t m_PingAt = 0;
};

}  // namespace mp
