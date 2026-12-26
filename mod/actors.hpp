#pragma once
// The game's actors that are awake. On the game's thread, in a function of botw::OnFrame.
#include "base/game_module.hpp"
#include "base/hook.hpp"
#include "botw/text.hpp"
#include "game/addresses.hpp"
#include "game/layout.hpp"

namespace actors {

template <class T> T& Field(uintptr_t object, uint32_t at) { return *reinterpret_cast<T*>(object + at); }
template <class R, class... A> R Virtual(uintptr_t object, uint32_t at, A... a) {        // a function from an object's table
    return reinterpret_cast<R (*)(uintptr_t, A...)>(Field<uintptr_t>(Field<uintptr_t>(object, 0), at))(object, a...);
}

template <class F> void Each(F f) {
    const uintptr_t system = base::Variable<uintptr_t>(game::var_ActorSystem);
    if (!system) return;
    const uintptr_t head = system + game::ActorSystem_list;
    const int at = Field<int>(system, game::ActorSystem_nodeAt);
    unsigned n = 0;                                        // in case the list is ever broken
    for (uintptr_t node = Field<uintptr_t>(head, 8); node && node != head && n < 3000; ++n) {
        const uintptr_t next = Field<uintptr_t>(node, 8), actor = node - static_cast<uintptr_t>(at);
        if (Field<uint8_t>(actor, game::BaseProc_state) == game::kStateCalc) f(actor);
        node = next;
    }
}

inline const char* Name(uintptr_t a) { const char* n = Field<const char*>(a, game::Actor_name); return n ? n : ""; }
inline uint32_t Number(uintptr_t a) { return Field<uint32_t>(a, game::Actor_hash); }         // on the map; 0: it isn't from there
inline float X(uintptr_t a) { return Field<float>(a, game::Actor_matrix + 0xc); }
inline float Y(uintptr_t a) { return Field<float>(a, game::Actor_matrix + 0x1c); }
inline float Z(uintptr_t a) { return Field<float>(a, game::Actor_matrix + 0x2c); }
inline int* Life(uintptr_t a) { return Virtual<int*>(a, game::Actor_getLife); }              // null: it has none
inline float Squared(float x, float y, float z) { return x * x + y * y + z * z; }
inline float Far(uintptr_t a, float x, float y, float z) { return Squared(X(a) - x, Y(a) - y, Z(a) - z); }      // squared

// The animation it plays; "" if none.
inline const char* Does(uintptr_t a) {
    const uintptr_t list = Field<uintptr_t>(a, game::Actor_asList);
    if (!list || Field<int>(list, game::ASList_targets) < 1) return "";
    const uintptr_t target = Field<uintptr_t>(list, game::ASList_target);
    if (!target || Field<int>(target, game::ASTarget_slots) < 1) return "";
    const uintptr_t slot = Field<uintptr_t>(target, game::ASTarget_slot);
    if (!slot) return "";
    const uintptr_t text = base::Call<uintptr_t(uintptr_t)>(game::ASSlot_getASName)(slot);
    const char* s = text ? Field<const char*>(text, 8) : nullptr;
    return s ? s : "";
}
inline void Do(uintptr_t a, const char* animation) {
    const uintptr_t list = Field<uintptr_t>(a, game::Actor_asList);
    if (!list || !animation[0]) return;
    const botw::Text name(animation);
    base::Call<void(uintptr_t, const botw::Text*, float)>(game::ASList_setASByName)(list, &name, -1.0f);
}

}  // namespace actors
