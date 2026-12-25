// Draws the virtual keyboard headless and clicks a key with a simulated mouse.
#include "../src/VkView.h"
#include "imgui.h"
#include <cstdio>
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main() {
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    unsigned char* px; int tw, th; io.Fonts->GetTexDataAsRGBA32(&px, &tw, &th);
    io.DisplaySize = ImVec2(1280, 720);
    vkcore::Layout layout = vkcore::DefaultLayout();
    vkview::Params p;
    int pressedRow = -1, pressedCol = -1, presses = 0;
    vkview::Callbacks cb;
    cb.label = [](const vkcore::KeyDef& k, bool shifted) { return std::string(k.label) + (shifted ? "!" : ""); };
    cb.press = [&](int r, int c, bool) { pressedRow = r; pressedCol = c; ++presses; };

    auto frame = [&](const ImVec2* mouse, bool down) {
        io.DeltaTime = 1.0f / 60.0f;
        if (mouse) io.AddMousePosEvent(mouse->x, mouse->y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        vkview::Result r = vkview::Draw(p, layout, cb);
        ImGui::EndFrame(); ImGui::Render();
        return r;
    };
    vkview::Result r = frame(nullptr, false);       // first frame: the window sizes itself
    r = frame(nullptr, false);
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 500);
    CHECK(r.originX > 0 && r.originY > 0 && r.keyH > 10);

    // click the key 'a' (row 2, col 1)
    float tW, tH;
    auto placed = vkcore::Place(layout, r.unit, r.keyH, r.gap, &tW, &tH);
    ImVec2 centre;
    for (auto& k : placed) if (k.row == 2 && k.col == 1) centre = ImVec2(r.originX + r.pad + k.r.x + k.r.w * 0.5f, r.originY + r.pad + k.r.y + k.r.h * 0.5f);
    frame(&centre, false);
    frame(&centre, true);                            // mouse down on the key
    frame(&centre, false);
    CHECK(presses == 1);
    CHECK(pressedRow == 2 && pressedCol == 1);

    // a click outside any key does nothing
    ImVec2 outside(5, 5); presses = 0;
    frame(&outside, true); frame(&outside, false);
    CHECK(presses == 0);

    // shift / selection / flash states draw without assertions
    p.shiftOnce = true; p.caps = true; p.selRow = 3; p.selCol = 2; p.flashRow = 2; p.flashCol = 1; p.flash = 1.0f; p.help = "A type   B backspace";
    frame(nullptr, false);
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 500);
    ImGui::DestroyContext(ctx);
    std::printf(failures ? "%d FAILED\n" : "vk view smoke ok\n", failures);
    return failures ? 1 : 0;
}
