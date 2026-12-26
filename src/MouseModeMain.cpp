// Mouse Mode (Skyrim Legendary Edition port) - SKSE 1.7.3 plugin, x86.
// While active, the gamepad drives the Windows mouse: one stick moves it, buttons click / scroll,
// the other stick keeps working as the direction stick. It is toggled by an Input Manager action.
// Copyright (C) 2026. GPL-3.0-or-later (follows Input Manager).
#include "../core/Ini.h"
#include "InputManagerAPI.h"
#include "Win32Hooks.h"
#include <atomic>
#include <cmath>

namespace IM = InputManagerAPI;
using imcore::Ini;
using imcore::IniSection;

namespace {

struct PluginInfo { uint32_t infoVersion; const char* name; uint32_t version; };
struct SKSEInterface { uint32_t skseVersion, runtimeVersion, editorVersion, isEditor; };
constexpr uint32_t kRuntime_1_9_32 = 0x09200000;

constexpr uint32_t kPad = 266;  // gamepad codes = 266 + XInput mask (triggers 9 / 10)
const char* kActionName = "Mouse Mode";

struct Settings {
    bool hasInitializedInput = false;
    int mouseJoystick = 1;      // 0 = left stick, 1 = right stick
    int directionJoystick = 0;
    uint32_t scrollUp = kPad + XINPUT_GAMEPAD_DPAD_UP, scrollDown = kPad + XINPUT_GAMEPAD_DPAD_DOWN;
    uint32_t rightClick = kPad + 10, leftClick = kPad + 9;  // RT, LT
    uint32_t scrollClick = kPad + XINPUT_GAMEPAD_RIGHT_THUMB;
    uint32_t confirm = kPad + XINPUT_GAMEPAD_A, cancel = kPad + XINPUT_GAMEPAD_B;
    uint32_t exitMode = kPad + XINPUT_GAMEPAD_BACK;
    bool beep = true;
    bool confirmOnlyInMenus = true;  // A / B become confirm / cancel only while a menu is open (like the original)
    float mouseSpeed = 12.0f;   // pixels per 1/60 s at full deflection
    float deadzone = 0.15f;
} S;

HMODULE g_self;
std::string g_dir, g_iniPath;
std::atomic<bool> g_active{false};
int g_actionId = -1;

void SaveSettings() {
    Ini ini; IniSection& s = ini.Get("MouseMode");
    s.SetInt("HasInitializedInput", S.hasInitializedInput);
    s.SetInt("MouseJoystick", S.mouseJoystick); s.SetInt("DirectionJoystick", S.directionJoystick);
    s.SetInt("ButtonScrollUp", S.scrollUp); s.SetInt("ButtonScrollDown", S.scrollDown);
    s.SetInt("ButtonRightClick", S.rightClick); s.SetInt("ButtonLeftClick", S.leftClick);
    s.SetInt("ButtonScrollClick", S.scrollClick);
    s.SetInt("ButtonConfirm", S.confirm); s.SetInt("ButtonCancel", S.cancel); s.SetInt("ButtonExitMouseMode", S.exitMode);
    s.SetInt("FeedbackBeep", S.beep); s.SetInt("ConfirmOnlyInMenus", S.confirmOnlyInMenus); s.SetFloat("MouseSpeed", S.mouseSpeed); s.SetFloat("Deadzone", S.deadzone);
    ini.Save(g_iniPath);
}
void LoadSettings() {
    Ini ini;
    if (!ini.Load(g_iniPath)) { SaveSettings(); return; }
    IniSection& s = ini.Get("MouseMode");
    S.hasInitializedInput = s.GetBool("HasInitializedInput", false);
    S.mouseJoystick = s.GetInt("MouseJoystick", S.mouseJoystick); S.directionJoystick = s.GetInt("DirectionJoystick", S.directionJoystick);
    S.scrollUp = s.GetInt("ButtonScrollUp", S.scrollUp); S.scrollDown = s.GetInt("ButtonScrollDown", S.scrollDown);
    S.rightClick = s.GetInt("ButtonRightClick", S.rightClick); S.leftClick = s.GetInt("ButtonLeftClick", S.leftClick);
    S.scrollClick = s.GetInt("ButtonScrollClick", S.scrollClick);
    S.confirm = s.GetInt("ButtonConfirm", S.confirm); S.cancel = s.GetInt("ButtonCancel", S.cancel);
    S.exitMode = s.GetInt("ButtonExitMouseMode", S.exitMode);
    S.beep = s.GetBool("FeedbackBeep", true); S.confirmOnlyInMenus = s.GetBool("ConfirmOnlyInMenus", true); S.mouseSpeed = s.GetFloat("MouseSpeed", 12.0f); S.deadzone = s.GetFloat("Deadzone", 0.15f);
}

// ---------------------------------------------------------------- mouse output
void SendMouse(DWORD flags, DWORD data = 0, LONG dx = 0, LONG dy = 0) {
    INPUT in = {}; in.type = INPUT_MOUSE; in.mi.dwFlags = flags; in.mi.mouseData = data; in.mi.dx = dx; in.mi.dy = dy;
    SendInput(1, &in, sizeof(INPUT));
}

bool IsDown(uint32_t code, const XINPUT_GAMEPAD& g) {
    if (code == 0) return false;
    uint32_t k = code - kPad;
    if (k == 9) return g.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
    if (k == 10) return g.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
    return (g.wButtons & k) != 0;
}
void Strip(uint32_t code, XINPUT_GAMEPAD& g) {  // remove a mapped button from what the game sees
    if (code == 0) return;
    uint32_t k = code - kPad;
    if (k == 9) g.bLeftTrigger = 0; else if (k == 10) g.bRightTrigger = 0; else g.wButtons &= (WORD)~k;
}

struct Held { bool left = false, right = false, middle = false, exitDown = false, up = false, down = false; double nextWheel = 0; };
Held H;
double g_lastMove = 0;
float g_remX = 0, g_remY = 0;

void ReleaseMouse() {
    if (H.left) SendMouse(MOUSEEVENTF_LEFTUP);
    if (H.right) SendMouse(MOUSEEVENTF_RIGHTUP);
    if (H.middle) SendMouse(MOUSEEVENTF_MIDDLEUP);
    H = Held{};
}

void SetActive(bool on) {
    if (g_active.exchange(on) == on) return;
    if (!on) ReleaseMouse();
    g_lastMove = 0;
    w32::Log("Mouse Mode %s", on ? "ON" : "OFF");
    if (S.beep) MessageBeep(on ? MB_OK : MB_ICONHAND);
}

void Transition(bool now, bool& was, DWORD downFlag, DWORD upFlag) {
    if (now && !was) SendMouse(downFlag);
    else if (!now && was) SendMouse(upFlag);
    was = now;
}

bool (*g_isMenuOpen)() = nullptr;  // InputManager.dll: a menu is open
w32::XInputGetStateFn g_orig = nullptr;
DWORD WINAPI HookXInput(DWORD index, XINPUT_STATE* st) {
    DWORD r = g_orig(index, st);
    if (r != ERROR_SUCCESS || !st || index != 0 || !g_active.load()) return r;

    XINPUT_GAMEPAD raw = st->Gamepad, out = st->Gamepad;
    const double t = w32::Now();

    // emergency exit
    bool exitNow = IsDown(S.exitMode, raw);
    if (exitNow && !H.exitDown) { H.exitDown = true; SetActive(false); Strip(S.exitMode, out); st->Gamepad = out; return r; }
    H.exitDown = exitNow;

    // sticks
    const bool mouseIsLeft = S.mouseJoystick == 0, dirIsLeft = S.directionJoystick == 0;
    float mx = (mouseIsLeft ? raw.sThumbLX : raw.sThumbRX) / 32767.0f;
    float my = (mouseIsLeft ? raw.sThumbLY : raw.sThumbRY) / 32767.0f;
    if (std::fabs(mx) > S.deadzone || std::fabs(my) > S.deadzone) {
        double dt = g_lastMove > 0 ? t - g_lastMove : 1.0 / 60.0;
        if (dt > 0.05) dt = 0.05;
        g_remX += (float)(mx * S.mouseSpeed * dt * 60.0);
        g_remY += (float)(-my * S.mouseSpeed * dt * 60.0);
        LONG ix = (LONG)g_remX, iy = (LONG)g_remY;
        if (ix || iy) { SendMouse(MOUSEEVENTF_MOVE, 0, ix, iy); g_remX -= ix; g_remY -= iy; }
    }
    g_lastMove = t;
    if (mouseIsLeft != dirIsLeft) {  // the mouse stick is consumed, the direction stick still reaches the game
        if (mouseIsLeft) { out.sThumbLX = 0; out.sThumbLY = 0; } else { out.sThumbRX = 0; out.sThumbRY = 0; }
    }

    // buttons
    Transition(IsDown(S.leftClick, raw), H.left, MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP);
    Transition(IsDown(S.rightClick, raw), H.right, MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP);
    Transition(IsDown(S.scrollClick, raw), H.middle, MOUSEEVENTF_MIDDLEDOWN, MOUSEEVENTF_MIDDLEUP);
    bool up = IsDown(S.scrollUp, raw), down = IsDown(S.scrollDown, raw);
    if (up || down) {
        bool fresh = (up && !H.up) || (down && !H.down);
        if (fresh || t >= H.nextWheel) {
            SendMouse(MOUSEEVENTF_WHEEL, (DWORD)(up ? WHEEL_DELTA : -WHEEL_DELTA));
            H.nextWheel = t + 0.12;
        }
    }
    H.up = up; H.down = down;

    // every mapped button is consumed; confirm / cancel become the game's A / B ("accept" / "cancel")
    const bool confirmDown = IsDown(S.confirm, raw), cancelDown = IsDown(S.cancel, raw);
    for (uint32_t c : {S.leftClick, S.rightClick, S.scrollClick, S.scrollUp, S.scrollDown, S.confirm, S.cancel}) Strip(c, out);
    const bool inMenu = !S.confirmOnlyInMenus || !g_isMenuOpen || g_isMenuOpen();  // outside menus they are swallowed, as in the original
    if (confirmDown && inMenu) out.wButtons |= XINPUT_GAMEPAD_A;
    if (cancelDown && inMenu) out.wButtons |= XINPUT_GAMEPAD_B;
    st->Gamepad = out;
    return r;
}

// ---------------------------------------------------------------- Input Manager link
void OnAction(int kind, int id, const char* name) {
    if (kind != 0) return;
    if ((g_actionId >= 0 && id == g_actionId) || (name && strcmp(name, kActionName) == 0)) SetActive(!g_active.load());
}

DWORD WINAPI Setup(void*) {
    for (int i = 0; i < 600 && !IM::RequestAPIDirectV2(); ++i) Sleep(100);
    if (!IM::_API) { w32::Log("Input Manager not found: Mouse Mode cannot be toggled"); return 0; }
    Sleep(1500);  // Input Manager finishes loading its actions in SKSEPlugin_Load; this is only a safety margin
    size_t n = IM::_API->GetInputCount(0);
    for (size_t i = 0; i < n; ++i) {
        const char* nm = IM::_API->GetInputName(0, (int)i);
        if (nm && strcmp(nm, kActionName) == 0) { g_actionId = (int)i; break; }
    }
    if (g_actionId < 0 && !S.hasInitializedInput) {
        g_actionId = IM::_API->CreateInput(0, kActionName);
        if (g_actionId >= 0) {
            IM::ActionInfo info = IM::_API->GetActionInfo(g_actionId);
            info.gamepadMainKey = kPad + XINPUT_GAMEPAD_RIGHT_SHOULDER;  // RB, hold
            info.gamepadMainAction = 2;
            info.holdDuration = 0.5f;
            info.isValid = true;
            IM::_API->UpdateActionMapping(g_actionId, info);
            w32::Log("action '%s' created (RB hold)", kActionName);
        }
    }
    if (HMODULE im = GetModuleHandleW(L"InputManager.dll")) g_isMenuOpen = (bool (*)())GetProcAddress(im, "InputManager_IsMenuOpen");
    w32::Log(g_isMenuOpen ? "menu detection available: Confirm / Cancel only act inside menus" : "menu detection not available: Confirm / Cancel always act");
    S.hasInitializedInput = true;
    SaveSettings();
    if (g_actionId >= 0) IM::_API->UpdateListener(0, g_actionId, "Mouse Mode", "Toggle Mouse Mode", true, nullptr, 0, nullptr, 0);
    w32::Log(IM::RegisterEventCallback(OnAction) ? "linked to Input Manager (action id %d)" : "could not register for Input Manager events (id %d)", g_actionId);
    w32::InstallXInputHook(HookXInput, &g_orig);
    return 0;
}

}  // namespace

extern "C" {
__declspec(dllexport) bool SKSEPlugin_Query(const SKSEInterface* skse, PluginInfo* info) {
    info->infoVersion = 1; info->name = "MouseMode"; info->version = 1;
    return !skse->isEditor && skse->runtimeVersion == kRuntime_1_9_32;
}
__declspec(dllexport) bool SKSEPlugin_Load(const SKSEInterface*) {
    g_dir = w32::ModuleDir(g_self) + "\\MouseMode";
    CreateDirectoryA(g_dir.c_str(), nullptr);
    g_iniPath = g_dir + "\\Settings.ini";
    w32::LogPath() = g_dir + "\\MouseMode.log";
    remove(w32::LogPath().c_str());
    w32::Log("--- Mouse Mode LE 0.10.0 ---");
    LoadSettings();
    if (HANDLE t = CreateThread(nullptr, 0, Setup, nullptr, 0, nullptr)) CloseHandle(t);
    return true;
}
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}
