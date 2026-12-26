// How the game does these was found out for BOTWRandomizer (22 Dec 2026); its skip.hpp has the notes.
#include "comfort.hpp"
#include "base/game_module.hpp"
#include "base/hook.hpp"
#include "base/log.hpp"
#include "base/pad.hpp"
#include "game/addresses.hpp"

namespace comfort {
namespace {

template <class T> T& Field(uintptr_t object, uint32_t at) { return *reinterpret_cast<T*>(object + at); }
bool Plausible(uintptr_t p) { return p >= 0x1000000 && p < 0x8000000000ull && (p & 7) == 0; }

// Runs every frame of an event. State: 1 and 4 can be skipped, 2 asks whether to, 3 is skipped. The game's own skip is used, so that
// the event ends as if the player had pressed the buttons: with all that it gives and changes.
base::Hook<void(uintptr_t)> SkipHook;
void OnSkip(uintptr_t player) {
    SkipHook.original(player);
    if (!Plausible(player)) return;
    const uintptr_t event = Field<uintptr_t>(player, 8);
    uint32_t& state = Field<uint32_t>(player, 0x10);
#if MOD_DEV
    static uint32_t s_State = 99;
    if (state != s_State) { s_State = state; base::Log("cutscene: state %u", state); }
#endif
    if (g_Skip == kSkipNone || !Plausible(event) || (state != 1 && state != 2 && state != 4)) return;
    state = 3;
    Field<uint64_t>(event, 0x340) |= 1ull << 37;
    base::Log("a cutscene was skipped");
}

base::Hook<bool(const void*)> ForbidHook;
bool OnForbid(const void* scene) { return ForbidHook.original(scene) && g_Skip != kSkipAll; }

base::Hook<void(uintptr_t, float)> LettersHook;
void OnLetters(uintptr_t letters, float seconds) {
    if (g_InstantText && Field<uint8_t>(letters, 0x5e)) Field<uint8_t>(letters, 0x60) = 2;         // the game's own way to show a page at once
    LettersHook.original(letters, seconds);
}

// Presses A on a page that has been written and has nothing to choose: at most three times, in case one does nothing.
base::Hook<void(uintptr_t)> DialogHook;
void OnDialog(uintptr_t dialog) {
    DialogHook.original(dialog);
    static unsigned s_Release = 0, s_Frames = 0, s_Presses = 0;
    static uintptr_t s_Dialog = 0;
    static uint32_t s_State = 0;
    if (s_Release && --s_Release == 0) base::pad::StopPressing();
    if (!Plausible(dialog)) return;
    const uint32_t state = Field<uint32_t>(dialog, 0x368);
    const uintptr_t choices = Field<uintptr_t>(dialog, 0x318);
    if (dialog != s_Dialog || state != s_State) { s_Dialog = dialog; s_State = state; s_Frames = s_Presses = 0; }
    else ++s_Frames;
    if (!g_TextGoesOn || state != 2 || s_Release || !Plausible(choices) || Field<uint8_t>(choices, 0x61) || s_Presses >= 3 || s_Frames < 10 * s_Presses) return;
    ++s_Presses;
    base::pad::Press(base::pad::Mask(base::pad::Button::A), 8);
    s_Release = 2;
}

}  // namespace

void Start() {
    SkipHook.Set(game::EventPlayer_handleEventSkip, OnSkip);
    ForbidHook.Set(game::DemoInfo_isForbidSkip, OnForbid);
    LettersHook.Set(game::LetterAnimControl_Update, OnLetters);
    DialogHook.Set(game::ScreenMessageDialog_onUpdate, OnDialog);
}

}  // namespace comfort
