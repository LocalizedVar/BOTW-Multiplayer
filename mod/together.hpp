#pragma once
// What the players of a server share besides things: the time of day, the weather, and that one can go to another. See Kind::Time and what follows it.
#include "client/client.hpp"

namespace together {

void Start(mp::Client& client, void (*show)(const char* text));            // after botw::StartWorld()

// On the client's thread.
void Joined();                                             // on this server, or again: it knows nothing of us yet
void Time(float hour, bool passed);
void Weather(uint8_t climate, uint8_t weather);
void Warp(const mp::Place& to);

}  // namespace together
