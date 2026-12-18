#pragma once
// Single cursor while KHA OS is open (see CursorFix.cpp).
namespace cursorfix {
void SetEnabled(bool on);
void Start();            // spawns the thread that waits for KHAOS.dll
bool HubOpen();          // KHA OS main window is open
bool MouseCaptured();    // the game must not see the mouse (hub or a hosted panel is open)
void FrameTick();        // call from the game's input thread, every frame
}
