#pragma once
#include <cstdint>
struct ImGuiIO;
// Virtual keyboard: typed with the mouse or the gamepad into whatever text field the game has focused.
// Keys are sent as DirectInput keys (see Inject.h); optionally also as characters posted to the game window.
namespace vk {
bool IsOpen();
void Open();
void Close();
void Toggle();
void PadButton(uint32_t mask, bool down);  // XInput button edges (input thread). mask 9 / 10 = left / right trigger
void PadSticks(int lx, int ly);            // left stick, every XInput poll
void FeedMouse(ImGuiIO& io, float w, float h);   // render thread, before ImGui::NewFrame
void Draw(float w, float h);                     // render thread, between NewFrame and Render
}
