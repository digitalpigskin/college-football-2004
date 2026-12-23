#pragma once

#include <cstdint>

#include "core/input.h"

// keyboard and mouse as the console's pad on port 0 (input_kbm.cpp)
namespace kbm {

// mouse-wheel notches (positive pushes the right stick up, negative down), from whoever owns the
// host's event pump this frame (overlay::Draw forwards ImGui's wheel while the settings panel is
// closed).
void NoteWheel(int notches);
// the pointer (SDL window coordinates) and the right and middle buttons, sampled by the SDL
// event loop each iteration (sdk/runtime/app/main_sdl.cpp CacheMouseState): SDL_GetMouseState
// may only be called on that thread, so the sample is cached in atomics that Apply reads on the
// guest's polling threads.
void NoteMouse(float x, float y, bool right, bool middle);

// app::GameInfo::pad: any guest thread, each poll. ORs the keyboard and mouse into port 0 and
// reports that port connected, pad or no pad, except between its pad being unplugged and the pad
// coming back or a key being pressed. Never clears what a real controller pressed.
void Apply(int port, input::Pad& pad);

}  // namespace kbm
