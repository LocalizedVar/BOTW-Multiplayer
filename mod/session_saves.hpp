#pragma once
// Whose save files the game uses. Until Decide() the game's saving thread waits; it asks for the first time at the title.
//
// kOwn     the game's own, untouched by us.
// kServer  files in "sd:/BOTW Multiplayer/session/": the client fills it when joining, and what the game saves there is sent
//          to the server. The player's own save is neither read nor written.
#include "client/client.hpp"

namespace saves {

enum Whose : uint32_t { kUndecided, kOwn, kServer };
void Start();                                              // in ModMain()
void Decide(Whose whose);                                  // once
Whose Decided();
bool Filled();                                             // the server's files have arrived
bool Unsent();                                             // something was saved that the server doesn't have yet
mp::SaveStore* Store();

}  // namespace saves
