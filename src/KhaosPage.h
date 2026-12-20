#pragma once
namespace khaospage {
void Init();
void Lock();    // ImGui has one global current context: every use of it, page or HUD, goes through this lock
void Unlock();
}
