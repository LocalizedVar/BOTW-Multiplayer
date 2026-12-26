#pragma once
// The console: D-Pad Down and A while playing. What the player can set, what the server has set, and who is here.
// The game goes on behind it: with others around it can't be paused.
#include "client/client.hpp"
#include "ui/widgets.hpp"

class Console : public ui::Widgets {
public:
    void Load();                                           // the player's settings, from settings.txt
    void Tick(ui::Canvas& c, mp::Client& client, uint8_t rules);           // every picture while playing; draws itself when open
    bool IsOpen() const { return m_Open; }

private:
    void Save();
    void Change(int by);
    void Draw(ui::Canvas& c, mp::Client& client, uint8_t rules);
    bool m_Open = false, m_Held = false;
    int m_Row = 0, m_Top = 0;
};
