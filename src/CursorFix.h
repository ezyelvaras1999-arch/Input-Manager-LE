#pragma once
// Single cursor while KHA OS is open (see CursorFix.cpp).
namespace cursorfix {
void SetEnabled(bool on);
void SetRestoreHidden(bool on);
void SetPageProbe(bool (*probe)());  // the Input Manager page itself (this DLL's own KHAOS_IsMenuOpen is skipped)  // hide the Windows cursor again when KHA OS closes
void TickFromInput();             // call from the game's input polling (fallback if the window is not found yet)
void Start();                    // spawns the worker that waits for KHAOS.dll and the game window
bool HubOpen();                  // KHA OS main window is open
bool MouseCaptured();            // the game must not see the mouse (hub or a hosted panel is open)
}
