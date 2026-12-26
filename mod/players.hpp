#pragma once
// The other players in this player's world: as Link, in what they wear, moving as they do.
#include "client/client.hpp"
#include "ui/draw.hpp"

namespace players {

void Start(mp::Client& client);                            // in ModMain(), after botw::StartWorld()
// Those who can be seen here, where they are drawn. On the game's thread.
struct Seen { uint32_t number; float x, y, z, turn; };
unsigned Near(Seen (&out)[16]);
bool SameMap(const mp::Place& place);                      // as this player's
void MapHere(char (&out)[32]);                             // for mp::Place
void DrawNames(ui::Canvas& canvas);                        // on the drawing thread

}  // namespace players
