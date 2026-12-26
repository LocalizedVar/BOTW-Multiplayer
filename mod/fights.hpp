#pragma once
// Players can hurt each other, if the server says so. Who hits says it, by where the others are drawn there; who is hit loses the hearts.
#include "client/client.hpp"

namespace fights {

void Start(mp::Client& client, void (*show)(const char* text));            // in ModMain()
void Struck(uint32_t who, uint16_t quarters, bool down);   // on the client's thread

}  // namespace fights
