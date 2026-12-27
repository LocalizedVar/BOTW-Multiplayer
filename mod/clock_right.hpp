#pragma once
// What to do with the game's clock when the server's says something else. Needs no game.

namespace clock_right {

enum Do { kFine, kSet, kPass };                            // kPass: a day has to end at midnight, or merchants and the blood moon would miss it

inline float Later(float hour, float by) {
    hour += by;
    while (hour >= 24) hour -= 24;
    return hour;
}

inline Do What(float now, float want, bool passed) {
    constexpr float kMuch = 5.0f / 60;                     // five minutes of the game, five seconds of ours
    if (now < 0) return kFine;
    float ahead = want - now;                              // the shorter way round
    if (ahead > 12) ahead -= 24;
    if (ahead < -12) ahead += 24;
    if (ahead < kMuch && ahead > -kMuch) return kFine;     // also after waiting: a day too many would pass
    return passed || (ahead > 0 && want < now) ? kPass : kSet;
}

}  // namespace clock_right
