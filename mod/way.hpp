#pragma once
// How far away someone is, and in which direction, in words. Needs no game.
#include "shared/protocol.hpp"
#include "ui/text_util.hpp"

namespace way {

inline float Metres(const mp::Place& a, const mp::Place& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return __builtin_sqrtf(x * x + y * y + z * z);
}

inline const char* Where(float x, float z) {               // the game's x goes to the east, z to the south
    const float ax = x < 0 ? -x : x, az = z < 0 ? -z : z;
    constexpr float kSteep = 2.4142f;                      // an eighth of a circle each
    if (ax > az * kSteep) return x > 0 ? "east" : "west";
    if (az > ax * kSteep) return z > 0 ? "south" : "north";
    return z > 0 ? x > 0 ? "south-east" : "south-west" : x > 0 ? "north-east" : "north-west";
}

template <class S> void Far(S& to, float metres) {         // "85 m", "1.2 km"
    const int m = static_cast<int>(metres);
    if (m < 1000) to.Num(m).Add(" m");
    else to.Num(m / 1000).Ch('.').Num(m / 100 % 10).Add(" km");
}

inline const char* Place(const char* map) {                // of mp::Place, for people
    if (!map[0]) return "";
    if (mp::names::Begins(map, "MainField")) return "outside";
    if (mp::names::Begins(map, "AocField")) return "in the Trial of the Sword";
    return mp::names::Has(map, "Remains") ? "in a Divine Beast" : mp::names::Has(map, "Dungeon") ? "in a shrine" : "elsewhere";
}

}  // namespace way
