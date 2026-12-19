#pragma once
#include <cstdint>
// Hides input from the GAME's own event receivers (gameplay + menus) while a condition holds,
// without touching what other plugins (KHA OS) receive.
namespace inputgate {
struct Config {
    const bool* blockKey = nullptr;  // 256 entries, DirectInput scan codes
    bool blockMouse = true;
    bool blockPadNav = true;         // D-pad + left stick
    bool blockPadConfirm = true;     // A
    bool (*captured)() = nullptr;    // true while input must be hidden from the game
};
void Start(const Config& cfg);
void Update(const Config& cfg);  // settings changed in the page
long BlockedEvents();
long PatchedSinks();
}
