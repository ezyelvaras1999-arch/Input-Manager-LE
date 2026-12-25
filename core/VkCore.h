// Virtual keyboard logic with no Windows or ImGui dependency: layout, gamepad navigation, Shift / Caps.
#pragma once
#include <string>
#include <vector>

namespace vkcore {

enum KeyKind { kNormal = 0, kShift = 1, kCaps = 2, kClose = 3 };
struct KeyDef { int dik; float w; const char* label; int kind; };   // label: text for keys that print nothing / fallback for the others
struct Row { float offset; std::vector<KeyDef> keys; };
using Layout = std::vector<Row>;

struct Rect { float x, y, w, h; };
struct Placed { int row, col; Rect r; const KeyDef* def; };

Layout DefaultLayout();
std::vector<Placed> Place(const Layout& l, float unit, float keyH, float gap, float* totalW, float* totalH);
bool IsLetter(int dik);                       // keys whose character changes with Caps Lock
const char* BaseLabel(const KeyDef& k);       // US-layout label for tests and as a fallback

enum { kModShift = 1 };
struct Out { bool valid = false; int dik = 0; int mods = 0; bool close = false; };

class State {
public:
    int row = 1, col = 1;
    bool shiftOnce = false, caps = false;
    void Move(const Layout& l, int dRow, int dCol);              // gamepad: wraps inside a row, picks the closest key between rows
    Out Press(const KeyDef& k);                                  // what to send for this key (also handles Shift / Caps / close)
    Out PressDik(int dik);                                       // a key addressed directly (pad shortcuts: Backspace, Space, ...)
    void ToggleShift() { shiftOnce = !shiftOnce; }
    void ToggleCaps() { caps = !caps; }
};

}  // namespace vkcore
