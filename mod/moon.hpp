#pragma once
// A blood moon tonight, for all or for nobody: what this player's game has to do for that. Needs no game. Times in milliseconds.
#include <cstdint>

struct OneMoon {
    enum class Do : uint8_t { Nothing, Tell, Put };        // Tell: the server. Put: the game shall have one tonight, too
    void Joined() { m_Tonight = m_Told = false; }
    void Heard(bool tonight) {
        m_Tonight = tonight;
        if (!tonight) m_Told = true;                       // it was the server's midnight: ours may still be a moment away
    }
    // Every frame. `here`: the game has one tonight. `may`: this player's story is far enough for one.
    Do Frame(bool here, float hour, bool may, uint64_t now) {
        constexpr float kEarliest = 0.5f, kLatest = 23.9f; // hours: right after midnight it may be the last one's, and right before is too late
        if (!here) m_Told = false;
        if (hour < kEarliest || here == m_Tonight || (here ? m_Told : !may || hour > kLatest || now - m_Asked < 1000)) return Do::Nothing;
        (here ? m_Told : m_Tonight) = true;
        m_Asked = now;
        return here ? Do::Tell : Do::Put;
    }

private:
    bool m_Tonight = false;                                // for all, the server says
    bool m_Told = false;                                   // the server knows of ours, or it has been one already
    uint64_t m_Asked = 0;
};
