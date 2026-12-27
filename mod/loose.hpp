#pragma once
// Things that lie around without being from the map: what a player drops or throws, and what falls out of a crate or an enemy. The game that made one
// tells of it once it lies still; the others show a copy. Whoever picks it up has it, and it is gone for all.
#include "botw/world.hpp"
#include "client/client.hpp"
#include "news.hpp"

namespace loose {

void Start(mp::Client& client);
void Ended(uintptr_t actor);                               // on any of the game's threads: picked up, burnt, broken
void Spilled(uintptr_t actor);                             // likewise: something is about to leave things behind here
// On the game's thread.
void Take(const NewsItem& news);                           // kAnew, kDropped or kTaken
void Frame(const botw::Matrix& link);                      // every frame. Link's place

}  // namespace loose
