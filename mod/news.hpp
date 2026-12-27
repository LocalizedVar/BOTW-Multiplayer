#pragma once
// What the server tells about enemies and things that lie around, until the game looks. That may take as long as the player likes: in a menu and while
// the game loads, Link isn't there. So what belongs together becomes one, and it can't fill up. No game is needed here.
//
// Whoever uses it keeps other threads out.
#include "shared/protocol.hpp"

struct NewsItem {
    enum Kind : uint8_t { kNone, kAnew, kHit, kDropped, kTaken } kind;
    bool sameWorld;                                        // kAnew: the numbers are those of before
    uint32_t number;                                       // the enemy's or the thing's
    uint32_t lost;                                         // kHit: quarters of a heart
    uint32_t who, theirs;                                  // kDropped: see mp::Kind::Drop
    mp::Thing thing;
};

class News {
public:
    void Anew(bool sameWorld) {                            // all that lies around is told again now
        m_Same = sameWorld && (m_Same || !m_Anew);
        m_Anew = true;
        for (NewsItem& i : m_Things) i.kind = NewsItem::kNone;
    }
    void Hit(uint32_t enemy, uint32_t lost) {
        for (NewsItem& i : m_Hits) if (i.kind && i.number == enemy) { i.lost += lost; return; }
        NewsItem& to = m_Hits[m_NextHit++ % kHits];        // the game has no more enemies than that awake
        to = {};
        to.kind = NewsItem::kHit; to.number = enemy; to.lost = lost;
    }
    void ForgetHits() { for (NewsItem& i : m_Hits) i.kind = NewsItem::kNone; }
    bool Dropped(uint32_t number, uint32_t who, uint32_t theirs, const mp::Thing& thing) {
        return Add({NewsItem::kDropped, false, number, 0, who, theirs, thing});
    }
    bool Taken(uint32_t number) {
        for (NewsItem& i : m_Things) if (i.kind == NewsItem::kDropped && i.number == number) { i.kind = NewsItem::kNone; return true; }
        return Add({NewsItem::kTaken, false, number, 0, 0, 0, {}});
    }
    bool Next(NewsItem& out) {                             // false: that was all
        if (m_Anew) {
            out = {};
            out.kind = NewsItem::kAnew;
            out.sameWorld = m_Same;
            m_Anew = false;
            return true;
        }
        for (NewsItem& i : m_Hits) if (i.kind) { out = i; i.kind = NewsItem::kNone; return true; }
        for (NewsItem& i : m_Things) if (i.kind) { out = i; i.kind = NewsItem::kNone; return true; }
        return false;
    }

private:
    // At most kMaxLoose lie around, and only of as many can the game still hear that they are taken.
    static constexpr unsigned kHits = 64, kThings = 2 * mp::kMaxLoose;
    bool Add(const NewsItem& n) {
        for (NewsItem& i : m_Things) if (!i.kind) { i = n; return true; }
        return false;
    }
    NewsItem m_Hits[kHits] = {}, m_Things[kThings] = {};
    unsigned m_NextHit = 0;
    bool m_Anew = false, m_Same = false;
};
