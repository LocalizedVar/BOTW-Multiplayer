#pragma once
// Small helpers for the game's actors, on top of the SDK's.
#include "botw/actors.hpp"
#include "shared/protocol.hpp"
#include "ui/text_util.hpp"

namespace actors {

inline constexpr float kPi = 3.14159265f;
// The way to a place another game has told takes a little longer than until the next one usually comes: else whoever goes there stands still between two.
inline constexpr float kLonger = 1.15f;
inline float Squared(float x, float y, float z) { return x * x + y * y + z * z; }
inline float Around(float turn) {                          // the same angle, from -pi to pi
    while (turn > kPi) turn -= 2 * kPi;
    while (turn < -kPi) turn += 2 * kPi;
    return turn;
}

struct Spot {
    float x = 0, y = 0, z = 0;
    float Far(float ax, float ay, float az) const { return Squared(x - ax, y - ay, z - az); }          // squared
    float Far(const Spot& o) const { return Far(o.x, o.y, o.z); }
};
inline Spot Of(const botw::Matrix& m) { return {m.X(), m.Y(), m.Z()}; }
inline Spot Of(uintptr_t actor) { return Of(botw::PlaceOf(actor)); }
inline Spot Of(const mp::Place& p) { return {p.x, p.y, p.z}; }

inline bool IsWeapon(uintptr_t a) {                        // not sheaths and quivers: they have other functions
    static constexpr const char* kKinds[] = {"Sword_", "Lsword_", "Spear_", "Bow_", "Shield_"};
    const char* name = botw::NameOf(a);
    if (!ui::StartsWith(name, "Weapon_")) return false;
    for (const char* k : kKinds) if (ui::StartsWith(name + 7, k)) return true;
    return false;
}

}  // namespace actors
