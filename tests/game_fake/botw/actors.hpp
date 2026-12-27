#pragma once
// In place of the ModdingSDK's: a list of actors in memory. For tests/shared_world_test.cpp.
#include <cstdint>
#include <list>
#include <string>
#include "botw/world.hpp"

namespace botw {

struct Bonus { uint32_t kinds, much; };
struct FakeActor {
    std::string name;
    uint32_t number = 0;                                   // on the map
    int life = 0;                                          // 0: it has none
    Matrix at{};
    bool awake = true;
    uintptr_t holder = 0;
    Bonus bonus{};
    std::string does = "Wait";
};
inline std::list<FakeActor> g_Actors;                      // a list, so that each keeps its place in memory
inline void (*g_Gone)(uintptr_t) = nullptr;
inline bool (*g_MayDrop)(uintptr_t) = nullptr;
inline bool (*g_MayThink)(uintptr_t) = nullptr;

inline FakeActor& Of(uintptr_t a) { return *reinterpret_cast<FakeActor*>(a); }
inline uintptr_t Address(FakeActor& a) { return reinterpret_cast<uintptr_t>(&a); }
template <class F> void EachActor(F f) { for (FakeActor& a : g_Actors) if (a.awake) f(Address(a)); }
inline const char* NameOf(uintptr_t a) { return Of(a).name.c_str(); }
inline uint32_t MapNumberOf(uintptr_t a) { return Of(a).number; }
inline int* LifeOf(uintptr_t a) { return Of(a).life ? &Of(a).life : nullptr; }
inline Matrix& PlaceOf(uintptr_t a) { return Of(a).at; }
inline void PutActor(uintptr_t a, const Matrix& to) { Of(a).at = to; }
inline uintptr_t HolderOf(uintptr_t a) { return Of(a).holder; }
inline Bonus& BonusOf(uintptr_t a) { return Of(a).bonus; }
inline const char* AnimationOf(uintptr_t a) { return Of(a).does.c_str(); }
inline void Animate(uintptr_t a, const char* does) { Of(a).does = does; }
inline int ItemValue(const char* actor, const char*, int = 0) { return std::string(actor) == "Enemy_Golem_Junior" ? 300 : 100; }
inline void End(uintptr_t a) {                             // the game says so before it goes
    if (g_Gone) g_Gone(a);
    g_Actors.remove_if([&](const FakeActor& x) { return &x == &Of(a); });
}
inline bool RemoveActor(uintptr_t a) { End(a); return true; }
inline void KillActor(uintptr_t a) { if (g_MayDrop) g_MayDrop(a); End(a); }
inline void OnGone(void (*f)(uintptr_t)) { g_Gone = f; }
inline void AskBeforeDrops(bool (*f)(uintptr_t)) { g_MayDrop = f; }
inline void AskBeforeThinking(bool (*f)(uintptr_t)) { g_MayThink = f; }

}  // namespace botw
