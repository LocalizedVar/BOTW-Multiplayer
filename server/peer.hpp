#pragma once
// Someone who is connected. Only for server.cpp, together.cpp and party.cpp.
#include <map>
#include <memory>
#include <set>
#include <string>
#include "../shared/sockets.hpp"
#include "server.hpp"

namespace mp {

uint64_t Now();                                            // milliseconds
bool InSight(const Place& a, const Place& b);
bool SameName(const std::string& a, const std::string& b); // big or small letters don't matter

struct Server::Peer {
    sockets::Socket socket;
    std::string from, player;
    uint32_t number = 0;                                   // 0: isn't in yet
    enum { kHello, kPassword, kIn } step = kHello;
    Account account{};                                     // while it logs in
    bool known = false;
    uint8_t nonce[kNonce] = {};
    bool placed = false, hidden = false;                   // hidden: a plugin doesn't want the others to see where they are
    Place place{};
    std::string pose;
    bool dressed = false;
    Look look{};
    std::set<uint32_t> knows;                              // of whom it was told where they are
    uint8_t team = 0, climate = kNoClimate;
    uint16_t life = 0, most = 0;                           // quarters of a heart; most 0: not known
    bool down = false;                                     // see Kind::Down
    uint32_t hurtBy = 0;                                   // the last player who has hit this one, at hurtAt
    uint64_t waited = 0, warped = 0, hurtAt = 0, beaten = 0;              // when last
    std::map<uint32_t, uint64_t> struck;                   // whom it has hurt, and when last
    SaveFiles toSend, arriving;
    std::string file;                                      // of `arriving`, the one that is coming
    size_t sent = 0, fileSize = 0, arrived = 0;
    uint32_t files = 0;                                    // sent
    bool sending = false;
    uint64_t since, heard;
    Inbox in;
    std::string out;                                       // not sent yet
    bool leaving = false;                                  // hang up once `out` is empty
    ~Peer() { sockets::Close(socket); }
};

inline bool Server::IsIn(const std::unique_ptr<Peer>& p) { return p && p->number && !p->leaving; }

}  // namespace mp
