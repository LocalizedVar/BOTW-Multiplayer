// How the players fare together: hearts next to names, helping each other up. What they know of each other is in together.cpp.
#include <cstring>
#include "peer.hpp"
#include "server.hpp"

namespace mp {
namespace {

constexpr float kHelpFrom = 6;                             // metres. The mod asks from nearer: both may have moved meanwhile
constexpr uint64_t kBlameMs = 10000, kBeatenMs = 3000;     // a blow counts as the reason that long; between two ends of the same player

}  // namespace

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

// ---- down, and up again ----------------------------------------------------------
// Whether someone lies there is up to their game, and so is when it is too late.

void Server::SetDown(Peer& p, bool down) {
    if (p.down == down) return;
    p.down = down;
    Writer m(Kind::Down);
    m.U32(p.number).U8(down);
    SendAll(0, m, &p);
}

bool Server::TakeDown(Peer& p, Reader& fields) {
    const bool down = fields.U8() != 0;
    if (!fields.Done()) return false;
    SetDown(p, down && m_Setup.helpUp);
    return true;
}

bool Server::TakeHelpUp(Peer& p, Reader& fields) {
    const uint32_t whom = fields.U32();
    if (!fields.Done()) return false;
    Peer* o = Find(whom);
    if (!o || o == &p || o->leaving || !o->down || p.down || !(TagOf(*o, p) & kTagFriend) || !o->placed || !p.placed) return true;
    const float x = o->place.x - p.place.x, y = o->place.y - p.place.y, z = o->place.z - p.place.z;
    if (strcmp(o->place.map, p.place.map) != 0 || x * x + y * y + z * z > kHelpFrom * kHelpFrom) return true;
    SetDown(*o, false);
    m_Setup.say(p.player + " helped " + o->player + " up");
    Writer m(Kind::HelpUp);
    m.U32(p.number);
    Send(*o, m);
    return true;
}

bool Server::TakeBeaten(Peer& p, Reader& fields) {
    const uint32_t by = fields.U32();
    if (!fields.Done()) return false;
    SetDown(p, false);
    if (p.beaten && Now() - p.beaten < kBeatenMs) return true;
    p.beaten = Now();
    const bool so = by && by == p.hurtBy && Find(by) && Now() - p.hurtAt < kBlameMs;                   // else it is only what the game says
    m_Events->Beaten(p.number, so ? by : 0);
    return true;
}

}  // namespace mp
