#pragma once
#include "Win32Hooks.h"
// Keyboard keys sent to the game. They are added to what DirectInput returns (state and buffered data), so the
// game, SKSE (Papyrus OnKeyDown) and every plugin see them as if the key had been pressed. The Input Manager itself
// never sees them: its own readers run on the real data first.
namespace inject {
void Press(uint32_t dik, int mods = 0);     // keeps the key (and its Shift / Ctrl / Alt) down until Release
void Release(uint32_t dik, int mods = 0);
void Pulse(uint32_t dik, int mods, int ms); // down for at least `ms` and two polls of the game, then up
void PulseDelayed(uint32_t dik, int mods, int ms, int delayMs);  // a Pulse that starts after delayMs (macros)
void ReleaseAll();
void Tick();                                // call every frame: scheduled releases and stuck-key safety
void ApplyState(uint8_t* keys256);          // DirectInput GetDeviceState (keyboard)
DWORD AppendData(DIDEVICEOBJECTDATA* d, DWORD n, DWORD capacity);  // DirectInput GetDeviceData (keyboard): returns the new count
long SentCount();
}
