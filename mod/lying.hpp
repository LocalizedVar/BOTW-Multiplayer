#pragma once
// Link has lost his last heart, and a friend may still come: how that goes on. Needs no game. Times are in milliseconds.
#include <cstdint>

struct Lying {
    static constexpr uint32_t kMost = 30000;               // so long he lies there
    static constexpr uint32_t kAloneMost = 3000;           // so long after the last friend has gone, or lies there, too
    static constexpr uint32_t kGiveUp = 1000;              // B has to be held

    enum class Then : uint8_t { Waits, Up, Dies };         // Up: without anyone's help, because nobody can give it any more
    // Every frame. `friends`: one who could help is near. `possible`: the server still lets them.
    Then Frame(uint64_t now, bool friends, bool possible, bool holdsB) {
        if (!m_Since) m_Since = m_Friends = m_NoB = now;
        if (friends) m_Friends = now;
        if (!holdsB) m_NoB = now;
        if (m_Dies) return Then::Dies;
        if (!possible) return Then::Up;
        m_Dies = now - m_Since >= kMost || now - m_Friends >= kAloneMost || now - m_NoB >= kGiveUp;
        return m_Dies ? Then::Dies : Then::Waits;
    }
    uint32_t Left(uint64_t now) const { return m_Since && now - m_Since < kMost ? kMost - static_cast<uint32_t>(now - m_Since) : 0; }

    bool Began() const { return m_Since != 0; }

private:
    uint64_t m_Since = 0, m_Friends = 0, m_NoB = 0;
    bool m_Dies = false;
};

// The friend stands next to him for a while.
struct Helping {
    static constexpr uint32_t kTakes = 3000, kAskAgain = 1000;
    uint32_t whom = 0;                                     // 0: nobody
    uint64_t since = 0;
    // Every frame, with who lies in reach. True: ask the server.
    bool Frame(uint64_t now, uint32_t inReach) {
        if (inReach != whom) { whom = inReach; since = now; m_Asked = 0; }
        if (!whom || now - since < kTakes || (m_Asked && now - m_Asked < kAskAgain)) return false;
        m_Asked = now;
        return true;
    }
    float Done(uint64_t now) const { return !whom ? 0 : now - since < kTakes ? static_cast<float>(now - since) / kTakes : 1; }

private:
    uint64_t m_Asked = 0;
};
