#pragma once
// What the server's plugins show and give: a board with lines, a countdown, items. See mp::Kind::Board and what follows it.
#include "client/client.hpp"
#include "ui/draw.hpp"

namespace addons {

void Start(mp::Client& client, void (*show)(const char* text));
void Draw(ui::Canvas& canvas);                             // on the drawing thread

// On the client's thread.
void Joined();                                             // on this server, or again: its plugins say anew what is to be seen
void Board(const char* title, const mp::BoardLine* lines, unsigned count);
void Countdown(const char* text, unsigned seconds);
void Give(const char* item);

}  // namespace addons
