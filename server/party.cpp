// How the players fare together: hearts next to names. What they know of each other is in together.cpp.
#include "peer.hpp"
#include "server.hpp"

namespace mp {

// ---- hearts --------------------------------------------------------------------

void Server::SendHealth(const Peer& of, Peer& to) {        // it belongs to the name: where that is hidden this is, too
    if (!of.most || !(TagOf(of, to) & kTagName)) return;
    Writer m(Kind::Health);
    m.U32(of.number).U16(of.life).U16(of.most);
    Send(to, m);
}

bool Server::TakeHealth(Peer& p, Reader& fields) {
    const uint16_t life = fields.U16(), most = fields.U16();
    if (!fields.Done() || !most || life > kMostHealth || most > kMostHealth) return false;
    p.life = life;
    p.most = most;
    for (const auto& o : m_Peers) if (IsIn(o) && o.get() != &p) SendHealth(p, *o);
    return true;
}

}  // namespace mp
