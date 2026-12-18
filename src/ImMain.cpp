// Input Manager (Skyrim Legendary Edition port) - SKSE 1.7.3 plugin, x86.
// Reads keyboard / mouse (DirectInput) and gamepad (XInput), runs the combo / tap / hold engine,
// exposes the Input Manager API to other plugins and keeps the KHA OS cursor unified.
// Copyright (C) 2026. GPL-3.0-or-later. Derived from Input Manager (GPL-3.0).
#include "../core/ActionStore.h"
#include "CursorFix.h"
#include "InputManagerAPI.h"
#include "Win32Hooks.h"
#include <atomic>
#include <deque>
#include <vector>

using namespace imcore;
namespace IM = InputManagerAPI;

namespace {

// ---- minimal SKSE 1.7.3 plugin interface (no SDK needed) ----
struct PluginInfo { uint32_t infoVersion; const char* name; uint32_t version; };
struct SKSEInterface { uint32_t skseVersion, runtimeVersion, editorVersion, isEditor; };
constexpr uint32_t kRuntime_1_9_32 = 0x09200000;

HMODULE g_self = nullptr;
std::string g_dir, g_actionsPath;
Engine g_engine;
CRITICAL_SECTION g_cbLock;
std::vector<IM::EventCallback> g_callbacks;
bool g_logEvents = false;
bool g_blockMouse = true, g_blockPadNav = true, g_blockPadConfirm = true;
bool g_blockKey[256];
volatile LONG g_nMouseBlocked = 0, g_nKeysBlocked = 0, g_nPadBlocked = 0;
double g_lastDiag = 0;
double g_lastSave = 0;

// ------------------------------------------------------------------ events out
void Dispatch(EventKind kind, int id, const std::string& name) {
    if (g_logEvents) w32::Log("event %s: %s (id %d)", kind == EventKind::Triggered ? "triggered" : "released", name.c_str(), id);
    std::vector<IM::EventCallback> cbs;
    EnterCriticalSection(&g_cbLock);
    cbs = g_callbacks;
    LeaveCriticalSection(&g_cbLock);
    for (auto cb : cbs) cb(kind == EventKind::Triggered ? 0 : 1, id, name.c_str());
}

// ------------------------------------------------------------------ input in
void Feed(uint32_t key, bool down) { g_engine.Feed(key, down, w32::Now()); }
void Pulse(uint32_t key) { double t = w32::Now(); g_engine.Feed(key, true, t); g_engine.Feed(key, false, t); }

uint8_t g_prevKeys[256];
uint8_t g_prevButtons[8];
void OnKeyboardState(const uint8_t* k) {
    for (int i = 0; i < 256; ++i) {
        uint8_t v = k[i] & 0x80;
        if (v != g_prevKeys[i]) { g_prevKeys[i] = v; Feed((uint32_t)i, v != 0); }
    }
}
void OnMouseState(const uint8_t* s, DWORD size) {
    if (size < 16) return;
    int32_t z; memcpy(&z, s + 8, 4);
    if (z > 0) Pulse(kMouseBase + 8); else if (z < 0) Pulse(kMouseBase + 9);
    int n = size >= 20 ? 8 : 4;
    for (int i = 0; i < n; ++i) {
        uint8_t v = s[12 + i] & 0x80;
        if (v != g_prevButtons[i]) { g_prevButtons[i] = v; Feed(kMouseBase + i, v != 0); }
    }
}
void OnData(w32::DevKind kind, const DIDEVICEOBJECTDATA* d, DWORD n) {
    for (DWORD i = 0; i < n; ++i) {
        const bool down = (d[i].dwData & 0x80) != 0;
        if (kind == w32::DevKind::Keyboard && d[i].dwOfs < 256) Feed(d[i].dwOfs, down);
        else if (kind == w32::DevKind::Mouse) {
            if (d[i].dwOfs >= 12 && d[i].dwOfs < 20) Feed(kMouseBase + (d[i].dwOfs - 12), down);
            else if (d[i].dwOfs == 8) { int32_t z = (int32_t)d[i].dwData; if (z > 0) Pulse(kMouseBase + 8); else if (z < 0) Pulse(kMouseBase + 9); }
        }
    }
}

void SaveIfDirty() {
    if (g_engine.TakeDirty()) {
        SaveActions(g_engine, g_actionsPath);
        w32::Log("actions saved");
    }
}
void OnFrame() {
    double t = w32::Now();
    g_engine.Tick(t);
    cursorfix::FrameTick();
    if (t - g_lastSave > 1.0) { g_lastSave = t; SaveIfDirty(); }
    if (t - g_lastDiag > 5.0) {
        g_lastDiag = t;
        static LONG lm = 0, lk = 0, lp = 0;
        if (g_nMouseBlocked != lm || g_nKeysBlocked != lk || g_nPadBlocked != lp) {
            w32::Log("KHA OS capture: hub=%d mouse calls hidden=%ld key events hidden=%ld pad frames filtered=%ld",
                     cursorfix::HubOpen() ? 1 : 0, (long)g_nMouseBlocked, (long)g_nKeysBlocked, (long)g_nPadBlocked);
            lm = g_nMouseBlocked; lk = g_nKeysBlocked; lp = g_nPadBlocked;
        }
    }
}
bool BlockMouse() {
    if (!g_blockMouse || !cursorfix::MouseCaptured()) return false;
    InterlockedIncrement(&g_nMouseBlocked);
    return true;
}
void FilterKeyboardState(uint8_t* k) {
    if (!cursorfix::MouseCaptured()) return;
    for (int i = 0; i < 256; ++i)
        if (g_blockKey[i] && k[i]) { k[i] = 0; InterlockedIncrement(&g_nKeysBlocked); }
}
DWORD FilterKeyboardData(DIDEVICEOBJECTDATA* d, DWORD n) {
    if (!cursorfix::MouseCaptured()) return n;
    DWORD o = 0;
    for (DWORD i = 0; i < n; ++i) {
        if (d[i].dwOfs < 256 && g_blockKey[d[i].dwOfs]) { InterlockedIncrement(&g_nKeysBlocked); continue; }
        d[o++] = d[i];
    }
    return o;
}

// XInput: gamepad buttons use the same codes as the original (266 + XInput mask; triggers 9 / 10).
w32::XInputGetStateFn g_origXInput = nullptr;
WORD g_prevPad = 0;
bool g_prevLT = false, g_prevRT = false;
DWORD WINAPI HookXInput(DWORD index, XINPUT_STATE* st) {
    DWORD r = g_origXInput(index, st);
    if (r == ERROR_SUCCESS && st && index == 0) {
        WORD b = st->Gamepad.wButtons;
        WORD diff = b ^ g_prevPad;
        if (diff) {
            for (int bit = 0; bit < 16; ++bit) {
                WORD m = (WORD)(1u << bit);
                if (diff & m) Feed(kGamepadBase + m, (b & m) != 0);
            }
            g_prevPad = b;
        }
        bool lt = st->Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
        bool rt = st->Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
        if (lt != g_prevLT) { g_prevLT = lt; Feed(kGamepadBase + 9, lt); }
        if (rt != g_prevRT) { g_prevRT = rt; Feed(kGamepadBase + 10, rt); }
        OnFrame();
        if ((g_blockPadNav || g_blockPadConfirm) && cursorfix::MouseCaptured()) {
            XINPUT_GAMEPAD& g = st->Gamepad;
            if (g_blockPadNav) {
                g.wButtons &= (WORD)~(XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT);
                g.sThumbLX = 0; g.sThumbLY = 0;
            }
            if (g_blockPadConfirm) g.wButtons &= (WORD)~XINPUT_GAMEPAD_A;
            InterlockedIncrement(&g_nPadBlocked);
        }
    }
    return r;
}
DWORD WINAPI XInputInstaller(void*) { w32::InstallXInputHook(HookXInput, &g_origXInput); return 0; }

// ------------------------------------------------------------------ API
Mapping ToMapping(const IM::ActionInfo& i) {
    Mapping m;
    m.pc = {i.pcMainKey, i.pcMainAction, i.pcMainTapCount, i.pcModifierKey, i.pcModAction, i.pcModTapCount};
    m.pad = {i.gamepadMainKey, i.gamepadMainAction, i.gamepadMainTapCount, i.gamepadModifierKey, i.gamepadModAction, i.gamepadModTapCount};
    m.gamepadGestureStick = i.gamepadGestureStick;
    m.useCustomTimings = i.useCustomTimings;
    m.holdDuration = i.holdDuration;
    m.tapWindow = i.tapWindow;
    return m;
}

const char* Keep(const std::string& s) {  // pointers handed to other plugins stay valid for a while
    static std::string ring[32];
    static LONG idx = 0;
    LONG k = (InterlockedIncrement(&idx) - 1) & 31;
    ring[k] = s;
    return ring[k].c_str();
}

IM::ActionUpdateResultV2 MakeResult(IM::ActionUpdateCode code, int id, int other, const char* fmt, ...) {
    IM::ActionUpdateResultV2 r;
    r.success = code == IM::ActionUpdateCode::kSuccess;
    r.code = code; r.requestedActionID = id; r.conflictingActionID = other;
    va_list ap; va_start(ap, fmt); vsnprintf(r.message, sizeof(r.message), fmt, ap); va_end(ap);
    return r;
}

class Api : public IM::IInputManagerV2 {
public:
    size_t GetInputCount(int type) override { return type == 0 ? g_engine.ActionCount() : 0; }
    const char* GetInputName(int type, int id) override {
        if (type != 0) return "Unknown";
        std::string n = g_engine.ActionName(id);
        return n.empty() ? "Unknown" : Keep(n);
    }
    int CreateInput(int type, const char* name) override {
        if (type != 0 || !name) return -1;  // motions / gestures are not part of this port yet
        int id = g_engine.CreateAction(name);
        if (id >= 0) SaveIfDirty();
        return id;
    }
    bool DeleteInput(int type, int id) override {
        if (type != 0) return false;
        bool ok = g_engine.DeleteAction(id);
        if (ok) SaveIfDirty();
        return ok;
    }
    void UpdateListener(int type, int id, const char* mod, const char* purpose, bool reg, const int* vm, int nm, const int* vo, int no) override {
        if (type != 0 || !mod) return;
        std::vector<int> a, b;
        if (vm && nm > 0) a.assign(vm, vm + nm);
        if (vo && no > 0) b.assign(vo, vo + no);
        g_engine.UpdateListener(id, mod, purpose ? purpose : "", reg, a, b);
    }
    size_t GetListenerCount(int type, int id) override { return type == 0 ? g_engine.ListenerCount(id) : 0; }
    const char* GetListenerModName(int type, int id, size_t index) override {
        return type == 0 ? Keep(g_engine.ListenerMod(id, index)) : "";
    }
    IM::ActionInfo GetActionInfo(int id) override {
        IM::ActionInfo i{};
        i.id = id; i.isValid = false; i.name = "";
        Mapping m;
        if (!g_engine.GetMapping(id, m)) return i;
        i.name = Keep(g_engine.ActionName(id));
        i.pcMainKey = m.pc.mainKey; i.pcMainAction = m.pc.mainAction; i.pcMainTapCount = m.pc.mainTaps;
        i.pcModifierKey = m.pc.modKey; i.pcModAction = m.pc.modAction; i.pcModTapCount = m.pc.modTaps;
        i.gamepadMainKey = m.pad.mainKey; i.gamepadMainAction = m.pad.mainAction; i.gamepadMainTapCount = m.pad.mainTaps;
        i.gamepadModifierKey = m.pad.modKey; i.gamepadModAction = m.pad.modAction; i.gamepadModTapCount = m.pad.modTaps;
        i.gamepadGestureStick = m.gamepadGestureStick;
        i.useCustomTimings = m.useCustomTimings; i.holdDuration = m.holdDuration; i.tapWindow = m.tapWindow;
        i.isValid = true;
        return i;
    }
    bool UpdateActionMapping(int id, const IM::ActionInfo& n) override { return UpdateActionMappingV2(id, n).success != 0; }
    uint32_t GetAPIVersion() const override { return IM::kAPIVersion2; }
    IM::ActionUpdateResultV2 UpdateActionMappingV2(int id, const IM::ActionInfo& n) override {
        using C = IM::ActionUpdateCode;
        Mapping old;
        if (!g_engine.GetMapping(id, old)) return MakeResult(C::kInvalidActionID, id, -1, "Action %d does not exist.", id);
        auto bad = [](int a) { return a < 0 || a > 4; };
        if (bad(n.pcMainAction) || bad(n.pcModAction) || bad(n.gamepadMainAction) || bad(n.gamepadModAction))
            return MakeResult(C::kInvalidMapping, id, -1, "Action states must be 0 (ignored), 1 (tap), 2 (hold) or 4 (press).");
        if (n.pcModAction == 3) return MakeResult(C::kInvalidPCGesture, id, -1, "Gestures are not supported in the LE port.");
        if (n.gamepadModAction == 3) return MakeResult(C::kInvalidGamepadGesture, id, -1, "Gestures are not supported in the LE port.");
        if (n.name && n.name[0] && g_engine.ActionName(id) != n.name) {
            int other = g_engine.FindAction(n.name);
            if (other >= 0 && other != id) return MakeResult(C::kNameConflict, id, other, "The name '%s' is already used by action %d.", n.name, other);
        }
        Mapping m = ToMapping(n);
        int c = g_engine.FindConflict(id, m, false);
        if (c >= 0) return MakeResult(C::kPCMappingConflict, id, c, "The keyboard / mouse mapping is already used by action %d.", c);
        c = g_engine.FindConflict(id, m, true);
        if (c >= 0) return MakeResult(C::kGamepadMappingConflict, id, c, "The gamepad mapping is already used by action %d.", c);
        if (n.name && n.name[0]) g_engine.RenameAction(id, n.name);
        if (!g_engine.SetMapping(id, m)) return MakeResult(C::kInternalError, id, -1, "Could not apply the mapping.");
        SaveIfDirty();
        return MakeResult(C::kSuccess, id, -1, "OK");
    }
    IM::MotionInfo GetMotionInfo(int id) override { IM::MotionInfo i{}; i.id = id; i.name = ""; i.isValid = false; return i; }
    bool UpdateMotionMapping(int, const IM::MotionInfo&) override { return false; }
};
Api g_api;

// DirectInput scan codes: W A S D, arrows | E, Space, Enter, numpad Enter
const char* kDefaultNav = "17,30,31,32,200,203,205,208";
const char* kDefaultConfirm = "18,57,28,156";
void ParseKeys(const std::string& list) {
    size_t i = 0;
    while (i < list.size()) {
        size_t j = list.find(',', i);
        if (j == std::string::npos) j = list.size();
        try { int v = std::stoi(list.substr(i, j - i)); if (v > 0 && v < 256) g_blockKey[v] = true; } catch (...) {}
        i = j + 1;
    }
}

void LoadSettings() {
    Ini ini;
    float hold = 0.5f, win = 0.35f;
    bool cursor = true;
    std::string path = g_dir + "\\Settings.ini";
    if (ini.Load(path)) {
        IniSection& s = ini.Get("General");
        hold = s.GetFloat("HoldDuration", hold);
        win = s.GetFloat("TapWindow", win);
        cursor = s.GetBool("UnifiedCursor", true);
        g_logEvents = s.GetBool("LogEvents", false);
        if (!s.Find("BlockMouse")) {  // settings file from an older version: add the new keys
            s.SetInt("BlockMouse", 1); s.SetInt("BlockNavigationKeys", 1); s.SetInt("BlockConfirmKeys", 1);
            s.Set("NavigationKeys", kDefaultNav); s.Set("ConfirmKeys", kDefaultConfirm);
            s.SetInt("BlockPadNavigation", 1); s.SetInt("BlockPadConfirm", 1);
            ini.Save(path);
        }
        g_blockMouse = s.GetBool("BlockMouse", true);
        g_blockPadNav = s.GetBool("BlockPadNavigation", true);
        g_blockPadConfirm = s.GetBool("BlockPadConfirm", true);
        memset(g_blockKey, 0, sizeof(g_blockKey));
        if (s.GetBool("BlockNavigationKeys", true)) ParseKeys(s.Find("NavigationKeys") ? *s.Find("NavigationKeys") : kDefaultNav);
        if (s.GetBool("BlockConfirmKeys", true)) ParseKeys(s.Find("ConfirmKeys") ? *s.Find("ConfirmKeys") : kDefaultConfirm);
    } else {
        IniSection& s = ini.Get("General");
        s.SetFloat("HoldDuration", hold); s.SetFloat("TapWindow", win);
        s.SetInt("UnifiedCursor", 1); s.SetInt("LogEvents", 0);
        s.SetInt("BlockMouse", 1); s.SetInt("BlockNavigationKeys", 1); s.SetInt("BlockConfirmKeys", 1);
        s.Set("NavigationKeys", kDefaultNav); s.Set("ConfirmKeys", kDefaultConfirm);
        s.SetInt("BlockPadNavigation", 1); s.SetInt("BlockPadConfirm", 1);
        ini.Save(path);
        ParseKeys(kDefaultNav); ParseKeys(kDefaultConfirm);
    }
    g_engine.SetDefaults(hold, win);
    cursorfix::SetEnabled(cursor);
    w32::Log("settings: hold=%.2f tapWindow=%.2f unifiedCursor=%d", hold, win, cursor ? 1 : 0);
}

}  // namespace

extern "C" {

__declspec(dllexport) bool SKSEPlugin_Query(const SKSEInterface* skse, PluginInfo* info) {
    info->infoVersion = 1; info->name = "InputManager"; info->version = 1;
    return !skse->isEditor && skse->runtimeVersion == kRuntime_1_9_32;
}

__declspec(dllexport) bool SKSEPlugin_Load(const SKSEInterface*) {
    InitializeCriticalSection(&g_cbLock);
    g_dir = w32::ModuleDir(g_self) + "\\InputManager";
    CreateDirectoryA(g_dir.c_str(), nullptr);
    w32::LogPath() = g_dir + "\\InputManager.log";
    remove(w32::LogPath().c_str());
    w32::Log("--- Input Manager LE 0.1.0 ---");
    LoadSettings();
    g_actionsPath = g_dir + "\\Actions.ini";
    if (LoadActions(g_engine, g_actionsPath)) w32::Log("%d action(s) loaded", (int)g_engine.ActionCount());
    g_engine.SetSink(Dispatch);

    w32::DiCallbacks cb;
    cb.onKeyboardState = OnKeyboardState; cb.onMouseState = OnMouseState; cb.onData = OnData;
    cb.blockMouse = BlockMouse; cb.onFrame = OnFrame;
    cb.filterKeyboardState = FilterKeyboardState; cb.filterKeyboardData = FilterKeyboardData;
    w32::InstallDirectInputHooks(cb);
    if (HANDLE t = CreateThread(nullptr, 0, XInputInstaller, nullptr, 0, nullptr)) CloseHandle(t);
    cursorfix::Start();
    return true;
}

__declspec(dllexport) void* GetInputManagerAPI() { return static_cast<IM::IInputManager*>(&g_api); }
__declspec(dllexport) void* GetInputManagerAPIEx(uint32_t version) {
    return version >= 1 && version <= IM::kAPIVersion2 ? static_cast<void*>(static_cast<IM::IInputManagerV2*>(&g_api)) : nullptr;
}
__declspec(dllexport) bool InputManager_RegisterEventCallback(IM::EventCallback cb) {
    if (!cb) return false;
    EnterCriticalSection(&g_cbLock);
    g_callbacks.push_back(cb);
    LeaveCriticalSection(&g_cbLock);
    return true;
}

}  // extern "C"

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}
