#include "comfort.hpp"
#include "base/game_module.hpp"
#include "base/hook.hpp"
#include "base/log.hpp"
#include "base/pad.hpp"
#include "botw/proc.hpp"

namespace comfort {
namespace {

using botw::Field;
// Whether something can be there: the console's programs have 39 bits of addresses and nothing in the lowest ones, and the game's objects begin at 8s.
bool Plausible(uintptr_t p) { return p >= 0x1000000 && p < 0x8000000000ull && (p & 7) == 0; }

// Runs every frame of an event. The game's own skip is used, so that the event ends as if the player had pressed the buttons: with all that it gives and
// changes. Its states: 0 can't be skipped, 1 and 4 can be, 2 asks whether to, 3 is skipped.
base::Hook<void(uintptr_t)> SkipHook;
void OnSkip(uintptr_t player) {
    SkipHook.original(player);
    if (!Plausible(player)) return;
    const uintptr_t event = Field<uintptr_t>(player, game::EventPlayer_event);
    uint32_t& state = Field<uint32_t>(player, game::EventPlayer_skipState);
#if MOD_DEV
    static uint32_t s_State = 99;
    if (state != s_State) { s_State = state; base::Log("cutscene: state %u", state); }
#endif
    if (g_Skip == kSkipNone || !Plausible(event) || (state != 1 && state != 2 && state != 4)) return;
    state = 3;
    Field<uint64_t>(event, game::Event_flags) |= 1ull << game::Event_skippedBit;
    base::Log("a cutscene was skipped");
}

base::Hook<bool(const void*)> ForbidHook;
bool OnForbid(const void* scene) { return ForbidHook.original(scene) && g_Skip != kSkipAll; }

base::Hook<void(uintptr_t, float)> LettersHook;
void OnLetters(uintptr_t letters, float seconds) {
    if (g_InstantText && Field<uint8_t>(letters, game::LetterAnimControl_types)) Field<uint8_t>(letters, game::LetterAnimControl_flush) = game::kFlushAll;
    LettersHook.original(letters, seconds);
}

// The states of a dialog:
//   1       the text is being written           -> 2, or 4 if there is something to choose
//   2       the page is there and waits for A   -> 5 or 10 for the next one, 6 at the end
//   4, 3    the choices open, and are open      -> 6
//   5, 10   between two pages                   -> 1
//   6, 7    it closes                           -> 7, then 10
// Presses A on a page that has been written and has nothing to choose: at most three times, in case one does nothing.
base::Hook<void(uintptr_t)> DialogHook;
void OnDialog(uintptr_t dialog) {
    DialogHook.original(dialog);
    static unsigned s_Release = 0, s_Frames = 0, s_Presses = 0;
    static uintptr_t s_Dialog = 0;
    static uint32_t s_State = 0;
    if (s_Release && --s_Release == 0) base::pad::StopPressing();
    if (!Plausible(dialog)) return;
    const uint32_t state = Field<uint32_t>(dialog, game::MessageDialog_state);
    const uintptr_t choices = Field<uintptr_t>(dialog, game::MessageDialog_choices);
    if (dialog != s_Dialog || state != s_State) { s_Dialog = dialog; s_State = state; s_Frames = s_Presses = 0; }
    else ++s_Frames;
    if (!g_TextGoesOn || state != game::kDialogWaits || s_Release || !Plausible(choices)) return;
    if (Field<uint8_t>(choices, game::DialogChoices_count) || s_Presses >= 3 || s_Frames < 10 * s_Presses) return;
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
