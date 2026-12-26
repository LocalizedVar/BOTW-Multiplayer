#pragma once
// Less waiting: cutscenes that skip themselves, and faster text. Each is off until the player turns it on in the console.
#include <atomic>
#include <cstdint>

namespace comfort {

enum Skip : uint8_t { kSkipNone, kSkipUsual, kSkipAll };   // kSkipAll: also the three the game doesn't let anyone skip
inline std::atomic<uint8_t> g_Skip{kSkipNone};
inline std::atomic<bool> g_InstantText{false}, g_TextGoesOn{false};

void Start();                                              // in ModMain()

}  // namespace comfort
