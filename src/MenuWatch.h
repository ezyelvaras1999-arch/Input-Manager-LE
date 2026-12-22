#pragma once
#include <string>
// Reads which game menus are open (Skyrim LE 1.9.32). Pure memory reads of the menu table; no engine calls.
namespace menuwatch {
// True when a menu that is not in `ignoreCsv` is open (comma separated names, case-insensitive). Refreshed ~10 times a second.
bool AnyBlockingMenuOpen(const char* ignoreCsv);
std::string OpenMenusText();  // "HUD Menu, Fader Menu", for the settings page
}
