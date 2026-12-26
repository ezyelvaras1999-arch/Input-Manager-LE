// State shared between the input side (ImMain.cpp) and the KHA OS page (KhaosPage.cpp).
#pragma once
#include "../core/ImCore.h"
#include <string>
#include <vector>

namespace imshared {

struct Config {
    float hold = 0.5f, tapWindow = 0.35f;
    bool autoTyping = true;            // typing mode switches on by itself while a text field has the focus
    bool papyrusEvents = true;         // send InputManager_ActionTriggered / _ActionReleased mod events
    bool unifiedCursor = true, restoreHiddenCursor = true, logEvents = false;
    bool blockMouse = true, blockNavKeys = true, blockConfirmKeys = true, blockPadNav = true, blockPadConfirm = true;
    // on-screen key monitor (HUD)
    bool hudKeyMonitor = false;
    bool hudAlways = true;             // keep the keyboard drawn while idle (false: only while something is pressed)
    bool hudShowMouse = true;
    bool hudHideInMenus = false;       // hide the keyboard / mouse monitor while a game menu is open
    char hudHideMenus[400] = "Cursor Menu,InventoryMenu,MagicMenu,MapMenu,Journal Menu,StatsMenu,TweenMenu,ContainerMenu,BarterMenu,GiftMenu,Dialogue Menu,Lockpicking Menu,Book Menu,Console,MessageBoxMenu,Sleep/Wait Menu,Crafting Menu,Training Menu,RaceSex Menu,Main Menu,Credits Menu,LevelUp Menu,Quantity Menu,FavoritesMenu,Tutorial Menu";  // the game menus that hide the monitor (an open menu in this list counts)
    int hudCorner = 2;                 // 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right
    float hudScale = 1.0f, hudOpacity = 0.8f, hudFade = 3.0f;
    // virtual keyboard
    float vkScale = 1.0f;
    int vkTextMode = 2;                // how it types: 0 keys (DirectInput), 1 keys + characters sent to the window, 2 characters only (default)
    int vkAutoOpen = 2;                // opens by itself when a text field has the focus: 0 never, 1 only with the gamepad, 2 always
    // Key layout, one text row each: "offset;code[:label[:width]],code..." (codes: DirectInput scan code, mouse 256+n).
    static constexpr int kHudRows = 6;
    char hudRows[kHudRows][200];
    Config() { for (int i = 0; i < kHudRows; ++i) ResetRow(i); }
    void ResetRow(int i) {
        static const char* d[kHudRows] = {"1.25;59:F1", "0;15:TAB:1.4,16:Q,17:W,18:E", "1.15;30:A,31:S,32:D", "0;29:CTRL:1.4,46:C,47:V", "", ""};
        const char* s = d[i]; int k = 0;
        for (; s[k] && k < 199; ++k) hudRows[i][k] = s[k];
        hudRows[i][k] = 0;
    }
    char navKeys[160] = "17,30,31,32,200,203,205,208";  // DirectInput scan codes: W A S D, arrows
    char confirmKeys[160] = "18,57,28,156";             // E, Space, Enter, numpad Enter
};

imcore::Engine& GetEngine();
Config GetConfig();
void SetConfig(const Config& c);  // applies and saves Settings.ini

struct Line { double age; std::string text; };  // age in seconds, oldest first
std::vector<Line> RecentLines();
struct Toast { std::string text; float age; };

struct HudSnapshot {
    struct Press { uint32_t code; float age; };
    struct ActionEv { std::string name; bool released; float age; };
    std::vector<uint32_t> held;     // codes down right now (oldest first)
    std::vector<Press> presses;     // newest last
    std::vector<ActionEv> actions;  // newest last
    std::vector<Toast> toasts;      // messages on the screen, oldest first
    bool typing = false;            // typing mode is on
    bool menuOpen = false;          // a game menu (not in the ignore list) is open
};
HudSnapshot GetHudSnapshot(float keepSeconds);
bool HudEnabled();               // the key monitor is switched on
bool HudNeedsDraw();             // monitor on, or a message / the typing indicator to show
void ShowToast(const std::string& text);
std::string OpenMenusText();     // names of the game menus open right now (settings page)
bool TypingActive();
void SetTyping(bool on, bool quiet = false);  // typing mode (shows a message unless quiet)
void MonitorTouch();                            // the page calls it while the Monitor tab is visible
void NoteExternal(const std::string& text);

}  // namespace imshared
