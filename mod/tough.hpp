#pragma once
// With more players near an enemy it has more life. Needs no game.
#include <cstdint>

namespace tough {

inline constexpr unsigned kMostOthers = 16;                // as many as the mod shows

// `percent` more for each further player.
inline int Life(int whole, unsigned percent, unsigned others) {
    return whole + static_cast<int>(static_cast<int64_t>(whole) * percent * others / 100);
}
// Nobody has hit it yet: it has what it would have for some number of players.
inline bool Unhurt(int life, int whole, unsigned percent) {
    for (unsigned n = 0; n <= kMostOthers; ++n) if (life == Life(whole, percent, n)) return true;
    return false;
}

}  // namespace tough
