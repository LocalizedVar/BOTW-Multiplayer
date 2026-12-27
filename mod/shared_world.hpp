#pragma once
// One world for all: what a player takes, breaks or kills is gone for the others, enemies move for all as in the game of one of them (enemies.hpp),
// what is dropped can be taken by anyone (loose.hpp), and a chest gives what is in it once. Whether it is so is up to the server: see Rules().
#include "client/client.hpp"

namespace shared_world {

void Start(mp::Client& client);                            // after players::Start()
uint8_t Rules();                                           // of the server, see enum mp::Rule; 0 when not connected
bool Shared();                                             // also while the connection is lost: what happens then is told afterwards
bool IsGone(uint32_t number);                              // whether something of the map has just been taken, broken or killed

}  // namespace shared_world
