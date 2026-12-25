#pragma once
// Single cursor while KHA OS is open (see CursorFix.cpp).
namespace cursorfix {
void SetEnabled(bool on);
void SetRestoreHidden(bool on);
void SetPageProbe(bool (*probe)());  // the Input Manager page itself (this DLL's own KHAOS_IsMenuOpen is skipped)  // hide the Windows cursor again when KHA OS closes
void TickFromInput();             // call from the game's input polling (fallback if the window is not found yet)
void Start();                    // spawns the worker that waits for KHAOS.dll and the game window
void SetExtraCapture(bool on);   // another overlay (the virtual keyboard) needs the cursor and owns the mouse
bool HubOnlyCaptured();          // KHA OS (hub, its page or a plugin panel), without the extra capture
void* GameWindow();              // the game's main window, or null until it is found
bool HubOpen();                  // KHA OS main window is open
bool MouseCaptured();            // the game must not see the mouse (hub or a hosted panel is open)
}
