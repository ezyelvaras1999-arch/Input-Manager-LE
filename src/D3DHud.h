#pragma once
// Draws the on-screen key monitor from a hook on the game's own Direct3D 9 device (IDirect3DDevice9::EndScene),
// with a private Dear ImGui context. It does not depend on KHA OS and never reports a menu as open.
namespace d3dhud {
void Start();
}
