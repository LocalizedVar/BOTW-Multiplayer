#pragma once
// The other players in this player's world: as Link, in what they wear, moving as they do.
#include "client/client.hpp"
#include "ui/draw.hpp"

namespace players {

void Start(mp::Client& client);                            // in ModMain(), after botw::StartWorld()
void DrawNames(ui::Canvas& canvas);                        // on the drawing thread

}  // namespace players
