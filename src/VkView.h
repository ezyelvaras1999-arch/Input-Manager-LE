// Drawing and mouse handling of the virtual keyboard (Dear ImGui only, no Windows dependency).
#pragma once
#include "../core/VkCore.h"
#include <functional>
#include <string>

namespace vkview {

struct Params {
    float displayW = 1280, displayH = 720;
    float scale = 1.0f, opacity = 0.85f;
    bool shiftOnce = false, caps = false;
    int selRow = -1, selCol = -1;          // the key the gamepad is on
    int flashRow = -1, flashCol = -1;      // the key just typed (short highlight)
    float flash = 0.0f;                    // 0..1
    const char* help = "";
};
struct Callbacks {
    std::function<std::string(const vkcore::KeyDef&, bool shifted)> label;     // what the key prints (layout aware)
    std::function<void(int row, int col, bool repeat)> press;                  // clicked with the mouse (repeat: held down)
};
struct Result { float originX = 0, originY = 0, pad = 0, unit = 0, keyH = 0, gap = 0; };

// Call between ImGui::NewFrame() and Render().
Result Draw(const Params& p, const vkcore::Layout& layout, const Callbacks& cb);

}  // namespace vkview
