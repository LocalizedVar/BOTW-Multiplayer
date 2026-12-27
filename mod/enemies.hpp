#pragma once
// Enemies near several players: one player's game moves each of them, the others show it as it is there. The server says whose; see mp::Kind::Mobs.
// Stone Taluses and Moldugas are too much to be moved from here: each game does that itself, and only their life is shared.
// The bosses of the story are everyone's own.
#include "client/client.hpp"
#include "botw/world.hpp"

namespace enemies {

inline std::atomic<uint16_t> g_Tougher{0};                 // percent, see tough.hpp. The server says so

void Start(mp::Client& client);
void Heard(uint32_t whose, const mp::Mob* mobs, unsigned count);           // on the client's thread
void Hit(uint32_t number, uint32_t lost);                  // by another player
// Every frame, after the blows of others: Link's place, and until when those have been looked at. What life is left is only news with the blow.
void Frame(const botw::Matrix& link, uint64_t upTo);
void Forget();                                             // Link is gone: they are about to be loaded anew

}  // namespace enemies
