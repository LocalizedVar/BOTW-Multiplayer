#include "client.hpp"

namespace mp {

void Client::Wait(unsigned ms) {
    const uint64_t until = network::Milliseconds() + ms;
    while (!m_Stop && network::Milliseconds() < until) network::Sleep(ms < 50 ? ms : 50);
}

void Client::Run() {
    if (!network::Start()) { Say("no network"); return; }
    unsigned retry = setup.firstRetryMs;
    bool told = false;                                     // one line for a server that is away, not one per try
    while (!m_Stop) {
        m_State = State::Connecting;
        const int connection = network::Open(setup.address, setup.port);
        bool wasIn = false;
        if (connection < 0) {
            if (!told) Say("the server can't be reached, trying again");
            told = true;
        } else {
            wasIn = Talk(connection);
            network::Close(connection);
        }
        if (m_State == State::Refused) return;             // asking again would change nothing
        m_State = State::Offline;
        if (wasIn) { retry = setup.firstRetryMs; told = false; }
        Wait(retry);
        if (!wasIn) retry = retry * 2 < setup.lastRetryMs ? retry * 2 : setup.lastRetryMs;
    }
}

bool Client::Talk(int connection) {
    m_In.Clear();
    Writer hello(Kind::Hello);
    hello.U32(kMagic).U16(kProtocol).Text(setup.project).Text(setup.player);
    if (!network::Send(connection, hello.Frame(), hello.Size())) return false;
    uint64_t heard = network::Milliseconds();
    m_PingAt = heard;
    while (!m_Stop) {
        const int n = network::Receive(connection, m_In.Room(), m_In.RoomSize(), 100);
        const uint64_t now = network::Milliseconds();
        if (n < 0) { Say("the connection is gone"); break; }
        if (n > 0) {
            heard = now;
            m_In.Added(static_cast<size_t>(n));
            Kind kind; const uint8_t* fields; size_t size;
            while (m_In.Next(kind, fields, size))
                if (!Take(kind, Reader(fields, size))) return m_State == State::Online;
            if (m_In.Broken()) { Say("this isn't our server"); break; }
        }
        if (now - heard > setup.silenceMs) { Say("no word from the server"); break; }
        if (m_State == State::Online && now - m_PingAt >= setup.pingMs) {
            m_PingAt = now;
            Writer ping(Kind::Ping);
            ping.U32(++m_PingNumber);
            if (!network::Send(connection, ping.Frame(), ping.Size())) { Say("the connection is gone"); break; }
        }
    }
    return m_State == State::Online;
}

// False: hang up.
bool Client::Take(Kind kind, Reader fields) {
    char text[kMaxText + 1];
    switch (kind) {
        case Kind::Welcome: {
            const uint32_t number = fields.U32();
            fields.Text(text);
            if (!fields.Ok()) { Say("a broken welcome"); return false; }
            m_Number = number;
            m_State = State::Online;
            Say(text);
            return true;
        }
        case Kind::Refused:
            fields.Text(text);
            m_State = State::Refused;
            Say(text);
            return false;
        case Kind::Pong:
            if (fields.U32() == m_PingNumber && fields.Ok()) {
                m_RoundTrip = static_cast<uint32_t>(network::Milliseconds() - m_PingAt);
                m_Pongs = m_Pongs + 1;
            }
            return true;
        default: return true;                              // from a newer server: not for us
    }
}

}  // namespace mp
