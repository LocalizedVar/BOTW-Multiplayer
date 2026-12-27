#pragma once
// The same weather for all who are in one climate: what to ask the game for, and when to tell the server what it is here. No game is needed here.
//
// Whoever uses it keeps other threads out.
#include "shared/protocol.hpp"

class Climates {
public:
    void Joined() { m_Heard = {mp::kNoClimate, mp::kNatural}; m_Ask = true; }
    void Heard(uint8_t climate, uint8_t weather) {         // mp::Kind::Weather
        const bool natural = weather >= mp::kWeathers;
        m_Heard = {climate, natural ? mp::kNatural : weather};
        m_Ask = m_Ask || natural;
    }
    // Every frame: where Link is, what the weather is, and whether the game does it by itself (not in a cutscene). settled: ticks it has to stay the same
    // before it is told. Returns what the game is to be asked for, kNatural: nothing. tell(climate, weather) is false if that isn't possible just now.
    template <class F> uint8_t Frame(uint8_t climate, uint8_t weather, bool byItself, uint64_t now, uint64_t settled, F tell) {
        if (m_Ask || climate != m_Climate) {               // first where we are: the answer may be what the weather has to be
            // What was heard for a climate may be long over when Link comes back to it, and nobody else may be there now.
            if (climate != m_Climate && m_Heard.climate != mp::kNoClimate) m_Heard = {mp::kNoClimate, mp::kNatural};
            m_Climate = climate;
            m_Told = mp::kNatural;
            m_Since = now;
            m_Ask = !tell(climate, mp::kNatural);
        }
        const bool here = m_Heard.climate == mp::kNoClimate || m_Heard.climate == climate;
        if (climate != mp::kNoClimate && here && m_Heard.weather != mp::kNatural) { m_Since = now; return m_Heard.weather; }
        if (weather != m_Last || !byItself) { m_Last = weather; m_Since = now; }
        if (climate != mp::kNoClimate && weather < mp::kWeathers && weather != m_Told && now - m_Since >= settled && tell(climate, weather)) m_Told = weather;
        return mp::kNatural;
    }

private:
    struct { uint8_t climate, weather; } m_Heard{mp::kNoClimate, mp::kNatural};              // kNoClimate: for all of them
    bool m_Ask = true;                                     // the server has to hear where we are
    uint8_t m_Climate = mp::kNoClimate, m_Told = mp::kNatural, m_Last = mp::kNatural;        // what it knows; what the weather was a frame ago
    uint64_t m_Since = 0;                                  // it is m_Last, and nobody else's
};
