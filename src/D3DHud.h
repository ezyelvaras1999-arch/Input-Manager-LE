#pragma once
// Draws the on-screen overlay (key monitor, messages, typing indicator) from hooks on the game's Direct3D 9 device,
// with a private Dear ImGui context. It does not depend on KHA OS and never reports a menu as open.
namespace d3dhud {
void Start();
// KHA OS hands the real device to the Input Manager page whenever the page is open. If the hooks installed at start-up
// never fire (something replaced the device's function table), they are installed on this device instead.
void NoteDevice(void* device);
}
