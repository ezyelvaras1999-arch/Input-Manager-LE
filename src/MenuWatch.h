#pragma once
#include <string>
// Reads which game menus are open (Skyrim LE 1.9.32). Pure memory reads of the menu table; no engine calls.
namespace menuwatch {
// True when one of the menus named in `countCsv` is open (comma separated, case-insensitive). Refreshed ~10 times a second.
// A list of the menus that COUNT (not of the ones to ignore): mods add menus that stay open all the time.
bool AnyBlockingMenuOpen(const char* countCsv);
bool AnyMenuOpen();           // any menu at all is open (the game's UI is up)
bool TextInputActive();       // the game says a text field has the focus (InputManager::allowTextInput)
std::string OpenMenusText();  // "HUD Menu, Fader Menu", for the settings page
}
