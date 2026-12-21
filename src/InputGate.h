#pragma once
#include <cstdint>
// Filters the input events that reach input receivers registered on the game's InputEvent dispatcher.
//  * the GAME's own receivers: hidden while `captured()` (KHA OS open) so the game ignores mouse / keys;
//  * every OTHER receiver (SKSE's Papyrus OnKeyDown, other plugins' hotkeys): hidden from the keyboard while
//    typing mode is on, so typing in a text field does not fire their hotkeys. The game keeps receiving the keys.
// KHA OS (KHAOS.dll) and this plugin are never filtered.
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
void SetTyping(bool on);
bool Typing();
long BlockedEvents();
long PatchedSinks();
long PatchedThirdParty();
}
