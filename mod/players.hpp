#pragma once
// The other players in this player's world: as Link, in what they wear, moving as they do.
#include "client/client.hpp"
#include "ui/draw.hpp"

namespace players {

void Start(mp::Client& client);                            // after botw::StartWorld()
// Those who can be seen here, where they are drawn. On the game's thread.
inline constexpr unsigned kMostSeen = 16;                  // the nearest ones: each is a second Link with clothes and weapons
struct Seen { uint32_t number; float x, y, z; bool down, isFriend; };     // see mp::Kind::Down and mp::kTagFriend
unsigned Near(Seen (&out)[kMostSeen]);
bool SameMap(const mp::Place& place);                      // as this player's
void MapHere(char (&out)[32]);                             // for mp::Place
void DrawNames(ui::Canvas& canvas);                        // on the drawing thread
ui::Color TeamColor(uint8_t team);
// From any thread. The one whose way is shown wherever they are, 0: nobody.
void Follow(uint32_t number);
uint32_t Followed();
struct Way { float metres; const char* where; };           // "north", ...
bool WayTo(const mp::Place& to, Way& out);                 // from this player. False: they are on another map, or this one isn't in the world

}  // namespace players
