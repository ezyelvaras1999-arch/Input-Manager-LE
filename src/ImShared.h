// State shared between the input side (ImMain.cpp) and the KHA OS page (KhaosPage.cpp).
#pragma once
#include "../core/ImCore.h"
#include <string>
#include <vector>

namespace imshared {

struct Config {
    float hold = 0.5f, tapWindow = 0.35f;
    bool unifiedCursor = true, restoreHiddenCursor = true, logEvents = false;
    bool blockMouse = true, blockNavKeys = true, blockConfirmKeys = true, blockPadNav = true, blockPadConfirm = true;
    // on-screen key monitor (HUD)
    bool hudKeyMonitor = false, hudShowActions = true, hudReportsOpen = false;
    int hudCorner = 2;                 // 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right
    float hudScale = 1.0f, hudOpacity = 0.55f, hudFade = 4.0f;
    int hudMaxLines = 6;
    char navKeys[160] = "17,30,31,32,200,203,205,208";  // DirectInput scan codes: W A S D, arrows
    char confirmKeys[160] = "18,57,28,156";             // E, Space, Enter, numpad Enter
};

imcore::Engine& GetEngine();
Config GetConfig();
void SetConfig(const Config& c);  // applies and saves Settings.ini

struct Line { double age; std::string text; };  // age in seconds, oldest first
std::vector<Line> RecentLines();
struct HudSnapshot {
    struct Press { uint32_t code; float age; };
    struct ActionEv { std::string name; bool released; float age; };
    std::vector<uint32_t> held;     // codes down right now (oldest first)
    std::vector<Press> presses;     // newest last
    std::vector<ActionEv> actions;  // newest last
};
HudSnapshot GetHudSnapshot(float keepSeconds);
void MonitorTouch();                            // the page calls it while the Monitor tab is visible
void NoteExternal(const std::string& text);

}  // namespace imshared
