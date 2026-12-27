#pragma once
// Chests that other players have opened are opened here, too, and the others hear of those this player opens.
#include "client/client.hpp"

namespace shared_chests {

// `show` is for the player: what they got from a chest someone else opened.
void Start(mp::Client& client, void (*show)(const char* text));

const char* NameOf(const char* item);                      // for people

}  // namespace shared_chests
