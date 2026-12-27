#pragma once
// With more players near an enemy it has more life. Needs no game.
#include <cstdint>

namespace tough {

// `percent` more for each further player.
inline int Life(int whole, unsigned percent, unsigned others) {
    return whole + static_cast<int>(static_cast<int64_t>(whole) * percent * others / 100);
}

}  // namespace tough
