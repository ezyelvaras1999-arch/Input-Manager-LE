#pragma once
#include <cstdint>
namespace khaospage {
void Init();
void Lock();    // ImGui has one global current context: every use of it, page or HUD, goes through this lock
void Unlock();
bool PageOpen();
// Key edges seen by the Input Manager (DirectInput scan codes). They feed the page's text fields: the game turns keys
// into text itself, so KHA OS does not always forward WM_CHAR.
void TextKey(uint32_t dik, bool down);
}
