#pragma once
// The console: D-Pad Down and A while playing. What the player can set, what the server has set, and who is here, where, and going to them.
// The game goes on behind it: with others around it can't be paused.
#include "client/client.hpp"
#include "ui/widgets.hpp"

class Console : public ui::Widgets {
public:
    void Load();                                           // the player's settings, from settings.txt
    void Tick(ui::Canvas& c, mp::Client& client, uint16_t rules);           // every picture while playing; draws itself when open
    bool IsOpen() const { return m_Open; }

private:
    void Save();
    void Change(int by);
    void Players(const ui::Pad& p, mp::Client& client);
    void Draw(ui::Canvas& c, mp::Client& client, uint16_t rules);
    void DrawPlayers(ui::Canvas& c, mp::Client& client);
    bool m_Open = false, m_Held = false, m_OnPlayers = false;              // which half the cursor is in
    int m_Row = 0, m_Top = 0;
    int m_Player = 0, m_PlayerTop = 0;
    mp::Other m_Others[mp::kMostOthers];
    unsigned m_Count = 0;
};
