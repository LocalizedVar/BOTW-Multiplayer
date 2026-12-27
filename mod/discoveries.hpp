#pragma once
// Shrines that others find are marked on this player's map, and the regions of towers they activate are uncovered. See Finds.
#include "client/client.hpp"

namespace discoveries {

void Start(mp::Client& client, void (*show)(const char* text));
void Heard(uint8_t what, const char* who);                 // on the client's thread

}  // namespace discoveries
