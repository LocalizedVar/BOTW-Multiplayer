#pragma once
// Shrines and towers: which ones the save has, which ones others have found, and what follows from that. Needs no game. See mp::Kind::Found.
#include "shared/protocol.hpp"
#include "ui/text_util.hpp"

class Finds {
public:
    void Heard(uint8_t what, const char* who) {            // who "": found before this player came
        if (!mp::GoodFind(what)) return;
        One& o = m_All[what];
        if (!o.theirs) mp::Copy(o.who, who);
        o.theirs = true;
    }
    // Another save: what it has is no news to anyone, and what it hasn't is missing again.
    void Loaded() {
        for (One& o : m_All) { o.here = false; o.tries = 0; }
        m_At = 0;
        m_Told = false;
    }
    // Every frame, a few at a time. isHere(what): the save has it. put(what): true if it does so soon. tell(what): true if the server will hear of it.
    // say(text): for the player. mayPut: the others' may be put into the save now.
    template <class H, class P, class T, class S> void Frame(bool mayPut, H isHere, P put, T tell, S say) {
        for (int i = 0; i < 5; ++i) {
            if (mp::GoodFind(m_At)) Look(m_At, mayPut, isHere, put, tell, say);
            if (++m_At < mp::kFinds) continue;
            m_At = 0;
            m_Told = true;
            if (!m_More) Sum(say);
            m_More = false;
        }
    }

private:
    static constexpr uint8_t kTries = 5;                   // then it isn't to be had in this version of the game, for example
    struct One { bool here, theirs, said; uint8_t tries; char who[mp::kMaxName + 1]; };

    template <class H, class P, class T, class S> void Look(uint8_t what, bool mayPut, H isHere, P put, T tell, S say) {
        One& o = m_All[what];
        if (isHere(what)) {
            if (!o.here) o.here = !m_Told || o.theirs || tell(what);
            return;
        }
        o.here = false;
        if (!o.theirs || !mayPut || o.tries >= kTries) return;
        ++o.tries;
        if (!put(what) || o.said) return;
        o.said = true;
        const bool tower = what >= mp::kFirstTower;
        if (!o.who[0]) { m_More = true; ++(tower ? m_Towers : m_Shrines); return; }
        say(ui::Str<96>().Add(o.who).Add(tower ? " has activated a tower. Your map shows that region now" : " has found a shrine. It is on your map").s);
    }
    template <class S> void Sum(S say) {
        if (!m_Shrines && !m_Towers) return;
        ui::Str<96> line;
        line.Add("On your map from the others: ");
        if (m_Shrines) line.Num(m_Shrines).Add(m_Shrines > 1 ? " shrines" : " shrine");
        if (m_Shrines && m_Towers) line.Add(" and ");
        if (m_Towers) line.Num(m_Towers).Add(m_Towers > 1 ? " towers" : " tower");
        say(line.s);
        m_Shrines = m_Towers = 0;
    }

    One m_All[mp::kFinds] = {};
    uint8_t m_At = 0;
    bool m_Told = false;                                   // all were looked at since the save was loaded
    int m_Shrines = 0, m_Towers = 0;                       // from before, put there and not told yet
    bool m_More = false;                                   // some in this round: there may be others behind them
};
