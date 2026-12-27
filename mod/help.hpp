#pragma once
// Who loses the last heart near a friend doesn't die at once: Link crouches there with a quarter of a heart, and the friend can help him up. See Lying.
#include "client/client.hpp"
#include "ui/draw.hpp"

namespace help {

void Start(mp::Client& client, void (*show)(const char* text));            // after players::Start()
void HurtBy(uint32_t player);                              // before that player's blow counts: what follows from it isn't held back
void HelpedUp(uint32_t who);                               // on the client's thread
void Draw(ui::Canvas& canvas);                             // on the drawing thread

}  // namespace help
