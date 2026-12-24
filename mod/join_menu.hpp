#pragma once
// The screen before the title: which server, who, and the password if the server asks for one. No game access here.
#include "client/client.hpp"
#include "ui/widgets.hpp"

class JoinMenu : public ui::Widgets {
public:
    struct Choice { ui::Str<64> address, port, player; };
    Choice choice;
    enum class Wish : uint8_t { None, Join, Cancel, Alone, Password };     // Password: see Typed()

    void Open(bool joinAtOnce) { ResetInput(); m_Page = kForm; m_AtOnce = joinAtOnce; }
    // busy: the client is still at work, or not finished yet. loading: we are in, the save is on its way.
    Wish Tick(const ui::Pad& held, mp::State state, bool busy, bool loading, bool known, const char* why);
    const char* Typed() const { return m_Password.s; }
    void Draw(ui::Canvas& c);

private:
    enum Page : uint8_t { kForm, kField, kWaiting, kPassword, kAgain };
    enum Line { kServer, kPort, kName, kJoin, kAlone, kRows };
    Wish Form(const ui::Pad& p, bool busy);
    void AskPassword(bool known);
    Page m_Page = kForm;
    int m_Row = kJoin, m_Top = 0;
    bool m_AtOnce = false, m_Loading = false, m_Known = false, m_Unreachable = false;
    unsigned m_Waited = 0;
    ui::Str<64> m_Password;
    ui::Str<256> m_Why;
    ui::Str<64> m_Title;
};
