// Input Manager (Skyrim Legendary Edition port) - SKSE 1.7.3 plugin, x86.
// Reads keyboard / mouse (DirectInput) and gamepad (XInput), runs the combo / tap / hold engine,
// exposes the Input Manager API to other plugins, keeps the KHA OS cursor unified and hosts its
// settings page inside KHA OS (KhaosPage.cpp).
// Copyright (C) 2026. GPL-3.0-or-later. Derived from Input Manager (GPL-3.0).
#include "../core/ActionStore.h"
#include "CursorFix.h"
#include "ImShared.h"
#include "InputGate.h"
#include "Inject.h"
#include "PapyrusEvents.h"
#include "SkseApi.h"
#include "VKeyboard.h"
#include "InputManagerAPI.h"
#include "D3DHud.h"
#include "KhaosPage.h"
#include "../core/AutoOpen.h"
#include "MenuWatch.h"
#include "Win32Hooks.h"
#include <algorithm>
#include <deque>
#include <vector>

using namespace imcore;
namespace IM = InputManagerAPI;

namespace {

using PluginInfo = skse::PluginInfo;
using SKSEInterface = skse::Interface;
constexpr uint32_t kRuntime_1_9_32 = 0x09200000;

HMODULE g_self = nullptr;
std::string g_dir, g_actionsPath, g_settingsPath;
Engine g_engine;
CRITICAL_SECTION g_cbLock, g_cfgLock, g_lineLock, g_hudLock;
bool g_locksReady = false;
std::vector<IM::EventCallback> g_callbacks;
imshared::Config g_cfg;
bool g_blockKey[256];
volatile LONG g_nMouseBlocked = 0;
double g_lastSave = 0, g_lastDiag = 0, g_monitorUntil = 0;

struct HudPress { uint32_t code; double t; };
struct HudAct { std::string name; bool released; double t; };
std::vector<uint32_t> g_held;
std::deque<HudPress> g_presses;
std::deque<HudAct> g_acts;
volatile LONG g_hudOn = 0;
struct HudToast { std::string text; double t; };
std::deque<HudToast> g_toasts;
double g_drawUntil = 0;  // the HUD has something to show until this time (messages)

void HudKey(uint32_t key, bool down) {
    EnterCriticalSection(&g_hudLock);
    auto it = std::find(g_held.begin(), g_held.end(), key);
    if (down) {
        if (it == g_held.end()) g_held.push_back(key);
        g_presses.push_back({key, w32::Now()});
        while (g_presses.size() > 40) g_presses.pop_front();
    } else if (it != g_held.end()) {
        g_held.erase(it);
    }
    LeaveCriticalSection(&g_hudLock);
}
void HudAction(const std::string& name, bool released) {
    EnterCriticalSection(&g_hudLock);
    g_acts.push_back({name, released, w32::Now()});
    while (g_acts.size() > 20) g_acts.pop_front();
    LeaveCriticalSection(&g_hudLock);
}

struct Stamped { double t; std::string s; };
std::deque<Stamped> g_lines;

void PushLine(const std::string& s) {
    EnterCriticalSection(&g_lineLock);
    g_lines.push_back({w32::Now(), s});
    while (g_lines.size() > 80) g_lines.pop_front();
    LeaveCriticalSection(&g_lineLock);
}

// ------------------------------------------------------------------ settings
void ParseKeys(const char* list) {
    std::string l = list;
    size_t i = 0;
    while (i < l.size()) {
        size_t j = l.find(',', i);
        if (j == std::string::npos) j = l.size();
        try { int v = std::stoi(l.substr(i, j - i)); if (v > 0 && v < 256) g_blockKey[v] = true; } catch (...) {}
        i = j + 1;
    }
}

void Apply(const imshared::Config& c) {  // g_cfgLock held by the caller
    g_cfg = c;
    g_engine.SetDefaults(c.hold, c.tapWindow);
    memset(g_blockKey, 0, sizeof(g_blockKey));
    if (c.blockNavKeys) ParseKeys(c.navKeys);
    if (c.blockConfirmKeys) ParseKeys(c.confirmKeys);
    g_hudOn = c.hudKeyMonitor ? 1 : 0;
    if (!c.hudKeyMonitor) { EnterCriticalSection(&g_hudLock); g_held.clear(); g_presses.clear(); g_acts.clear(); LeaveCriticalSection(&g_hudLock); }
    cursorfix::SetEnabled(c.unifiedCursor);
    cursorfix::SetRestoreHidden(c.restoreHiddenCursor);
    inputgate::Config gc;
    gc.blockKey = g_blockKey; gc.blockMouse = c.blockMouse; gc.blockPadNav = c.blockPadNav; gc.blockPadConfirm = c.blockPadConfirm;
    gc.captured = [] { return cursorfix::MouseCaptured(); };
    gc.keysCaptured = [] { return cursorfix::HubOnlyCaptured(); };
    inputgate::Update(gc);
}

void SaveSettingsFile(const imshared::Config& c) {
    Ini ini;
    IniSection& s = ini.Get("General");
    s.SetFloat("HoldDuration", c.hold); s.SetFloat("TapWindow", c.tapWindow);
    s.SetInt("AutoTypingMode", c.autoTyping); s.SetInt("PapyrusEvents", c.papyrusEvents);
    s.SetInt("UnifiedCursor", c.unifiedCursor); s.SetInt("RestoreHiddenCursor", c.restoreHiddenCursor); s.SetInt("LogEvents", c.logEvents);
    s.SetInt("BlockMouse", c.blockMouse); s.SetInt("BlockNavigationKeys", c.blockNavKeys); s.SetInt("BlockConfirmKeys", c.blockConfirmKeys);
    s.Set("NavigationKeys", c.navKeys); s.Set("ConfirmKeys", c.confirmKeys);
    s.SetInt("BlockPadNavigation", c.blockPadNav); s.SetInt("BlockPadConfirm", c.blockPadConfirm);
    IniSection& v = ini.Get("VirtualKeyboard");
    v.SetFloat("Scale", c.vkScale); v.SetInt("Typing", c.vkTextMode); v.SetInt("AutoOpen", c.vkAutoOpen);
    IniSection& h = ini.Get("Hud");
    h.SetInt("KeyMonitor", c.hudKeyMonitor); h.SetInt("AlwaysVisible", c.hudAlways); h.SetInt("ShowMouse", c.hudShowMouse);
        h.SetInt("HideInMenus", c.hudHideInMenus); h.Set("HideMenus", c.hudHideMenus);
    h.SetInt("Corner", c.hudCorner); h.SetFloat("Scale", c.hudScale); h.SetFloat("Opacity", c.hudOpacity);
    for (int i = 0; i < imshared::Config::kHudRows; ++i) h.Set("Row" + std::to_string(i + 1), c.hudRows[i]);
    ini.Save(g_settingsPath);
}

imshared::Config LoadSettingsFile() {
    imshared::Config c;
    Ini ini;
    if (!ini.Load(g_settingsPath)) { SaveSettingsFile(c); return c; }
    IniSection& s = ini.Get("General");
    c.hold = s.GetFloat("HoldDuration", c.hold); c.tapWindow = s.GetFloat("TapWindow", c.tapWindow);
    c.autoTyping = s.GetBool("AutoTypingMode", true); c.papyrusEvents = s.GetBool("PapyrusEvents", true);
    c.unifiedCursor = s.GetBool("UnifiedCursor", true); c.restoreHiddenCursor = s.GetBool("RestoreHiddenCursor", true);
    c.logEvents = s.GetBool("LogEvents", false);
    c.blockMouse = s.GetBool("BlockMouse", true); c.blockNavKeys = s.GetBool("BlockNavigationKeys", true);
    c.blockConfirmKeys = s.GetBool("BlockConfirmKeys", true);
    c.blockPadNav = s.GetBool("BlockPadNavigation", true); c.blockPadConfirm = s.GetBool("BlockPadConfirm", true);
    if (auto* v = s.Find("NavigationKeys")) snprintf(c.navKeys, sizeof(c.navKeys), "%s", v->c_str());
    if (auto* v = s.Find("ConfirmKeys")) snprintf(c.confirmKeys, sizeof(c.confirmKeys), "%s", v->c_str());
    IniSection& v = ini.Get("VirtualKeyboard");
    c.vkScale = std::min(3.0f, std::max(0.5f, v.GetFloat("Scale", 1.0f))); c.vkTextMode = std::min(2, std::max(0, v.GetInt("Typing", 2))); c.vkAutoOpen = std::min(2, std::max(0, v.GetInt("AutoOpen", 2)));
    IniSection& h = ini.Get("Hud");
    c.hudKeyMonitor = h.GetBool("KeyMonitor", false); c.hudAlways = h.GetBool("AlwaysVisible", true);
    c.hudShowMouse = h.GetBool("ShowMouse", true); c.hudHideInMenus = h.GetBool("HideInMenus", false);
    if (auto* v = h.Find("HideMenus")) snprintf(c.hudHideMenus, sizeof(c.hudHideMenus), "%s", v->c_str());  // (older files had IgnoreMenus: replaced)
    c.hudCorner = std::min(3, std::max(0, h.GetInt("Corner", 2)));
    c.hudScale = std::min(3.0f, std::max(0.5f, h.GetFloat("Scale", 1.0f)));
    c.hudOpacity = std::min(1.0f, std::max(0.1f, h.GetFloat("Opacity", 0.8f)));
    for (int i = 0; i < imshared::Config::kHudRows; ++i)
        if (auto* v = h.Find("Row" + std::to_string(i + 1))) snprintf(c.hudRows[i], sizeof(c.hudRows[i]), "%s", v->c_str());
    if (!s.Find("RestoreHiddenCursor") || !h.Find("Row1") || !h.Find("HideInMenus") || !h.Find("HideMenus") || !ini.Find("VirtualKeyboard") || !ini.Find("VirtualKeyboard")->Find("AutoOpen") || !s.Find("AutoTypingMode")) SaveSettingsFile(c);  // older file: add the new keys
    return c;
}

// ------------------------------------------------------------------ events out
std::vector<int> g_fxHeld;  // (actionId * 8 + effect index) of "send key, held" effects that are down right now
bool FxHeld(int slot) { return std::find(g_fxHeld.begin(), g_fxHeld.end(), slot) != g_fxHeld.end(); }
void FxSetHeld(int slot, bool on) {
    auto it = std::find(g_fxHeld.begin(), g_fxHeld.end(), slot);
    if (on && it == g_fxHeld.end()) g_fxHeld.push_back(slot);
    if (!on && it != g_fxHeld.end()) g_fxHeld.erase(it);
}

bool HasTypingEffect(const Mapping& m) {
    for (const auto& fx : m.effects)
        if (fx.type == kEffectToggleTyping || fx.type == kEffectTypingWhileHeld || fx.type == kEffectToggleKeyboard) return true;
    return false;
}

// What an action does by itself. Typing-mode effects always run (they are the way out of typing mode);
// the others stay quiet while typing so letters typed in a text field cannot fire anything.
void RunEffects(EventKind kind, int id, const Mapping& m, bool tapBinding) {
    const bool trig = kind == EventKind::Triggered, typing = imshared::TypingActive();
    for (size_t idx = 0; idx < m.effects.size(); ++idx) {
        const ActionEffect& fx = m.effects[idx];
        switch (fx.type) {
            case kEffectToggleTyping: if (trig) imshared::SetTyping(!typing); break;
            case kEffectTypingWhileHeld: imshared::SetTyping(trig); break;
            case kEffectToggleMonitor:
                if (trig && !typing) {
                    imshared::Config c = imshared::GetConfig();
                    c.hudKeyMonitor = !c.hudKeyMonitor;
                    imshared::SetConfig(c);
                    imshared::ShowToast(c.hudKeyMonitor ? "Key monitor ON" : "Key monitor OFF");
                }
                break;
            case kEffectMessage: if (trig && !typing) imshared::ShowToast(fx.text.empty() ? "(empty message)" : fx.text); break;
            case kEffectSendKey: {
                if (fx.code <= 0 || fx.code >= 256) break;
                const int slot = id * 8 + (int)idx;
                const bool pulse = fx.mode == kSendPulse || tapBinding;  // a tap has no release: always a short press
                if (trig) {
                    if (typing || cursorfix::MouseCaptured()) break;     // nothing is sent while typing or while KHA OS is open
                    if (pulse && fx.delay > 0) inject::PulseDelayed((uint32_t)fx.code, fx.mods, fx.ms, fx.delay);
                    else if (pulse) inject::Pulse((uint32_t)fx.code, fx.mods, fx.ms);
                    else if (!FxHeld(slot)) { inject::Press((uint32_t)fx.code, fx.mods); FxSetHeld(slot, true); }
                    char b[64]; snprintf(b, sizeof(b), "sent key %d%s", fx.code, pulse ? " (pulse)" : "");
                    PushLine(b);
                } else if (!pulse && FxHeld(slot)) {
                    inject::Release((uint32_t)fx.code, fx.mods);
                    FxSetHeld(slot, false);
                }
                break;
            }
            case kEffectToggleKeyboard: if (trig) vk::Toggle(); break;
            default: break;
        }
    }
}

void Dispatch(EventKind kind, int id, const std::string& name, bool tapBinding) {
    char buf[200];
    snprintf(buf, sizeof(buf), "%s: %s", kind == EventKind::Triggered ? "triggered" : "released", name.c_str());
    PushLine(buf);
    Mapping m;
    const bool have = g_engine.GetMapping(id, m);
    if (have) RunEffects(kind, id, m, tapBinding);
    if (imshared::TypingActive() && !(have && HasTypingEffect(m))) return;  // typing: nothing else reacts
    if (g_cfg.logEvents) w32::Log("event %s (id %d)", buf, id);
    std::vector<IM::EventCallback> cbs;
    EnterCriticalSection(&g_cbLock);
    cbs = g_callbacks;
    LeaveCriticalSection(&g_cbLock);
    for (auto cb : cbs) cb(kind == EventKind::Triggered ? 0 : 1, id, name.c_str());
    if (g_cfg.papyrusEvents) papyrus::SendActionEvent(kind == EventKind::Released, id, name.c_str());
}

// ------------------------------------------------------------------ input in
void Note(uint32_t key, bool down) {
    double t = w32::Now();
    if (down && t < g_monitorUntil) {
        char b[48]; snprintf(b, sizeof(b), "input %u", key);
        PushLine(b);
    }
}
double g_lastPadInput = -1, g_lastKbmInput = -1;  // which device the player used last
uint8_t g_edge[512];  // last state seen per key / mouse button: DirectInput reports each edge twice (state + buffered data)
bool NewEdge(uint32_t key, bool down) {
    if (key >= 512) return true;
    const uint8_t v = down ? 1 : 0;
    if (g_edge[key] == v) return false;
    g_edge[key] = v;
    return true;
}
void Feed(uint32_t key, bool down) { if (!NewEdge(key, down)) return; (key >= kGamepadBase ? g_lastPadInput : g_lastKbmInput) = w32::Now(); Note(key, down); if (key < 256) khaospage::TextKey(key, down); if (g_hudOn) HudKey(key, down); g_engine.Feed(key, down, w32::Now()); }
void Pulse(uint32_t key) { double t = w32::Now(); Note(key, true); if (g_hudOn) { HudKey(key, true); HudKey(key, false); } g_engine.Feed(key, true, t); g_engine.Feed(key, false, t); }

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

imcore::AutoOpen g_autoOpen;
double g_nextAuto = 0, g_textRisen = -1;
bool g_prevText = false, g_autoTypingSet = false;
void AutoKeyboardTick(double t) {
    if (t < g_nextAuto) return;
    g_nextAuto = t + 0.05;
    const int mode = g_cfg.vkAutoOpen;
    const bool wantText = mode != 0 || g_cfg.autoTyping || g_autoTypingSet;
    const bool text = wantText && menuwatch::TextInputActive();
    switch (g_autoOpen.Update(t, text, vk::IsOpen(), mode, g_lastPadInput > g_lastKbmInput)) {
        case imcore::AutoOpen::kOpen: w32::Log("virtual keyboard: opening by itself (a text field has the focus)"); vk::Open(); break;
        case imcore::AutoOpen::kClose: vk::Close(); break;
        default: break;
    }
    // Typing mode by itself while a text field has the focus (what the Type Mode mod does): other mods' hotkeys stay quiet
    if (text && !g_prevText) g_textRisen = t;
    if (g_cfg.autoTyping && text && !g_autoTypingSet && !imshared::TypingActive() && g_textRisen >= 0 && t - g_textRisen >= 0.15) {
        imshared::SetTyping(true, true); g_autoTypingSet = true;
    }
    if (!text) {
        g_textRisen = -1;
        if (g_autoTypingSet) { g_autoTypingSet = false; if (!vk::IsOpen()) imshared::SetTyping(false, true); }
    }
    g_prevText = text;
}

void SaveIfDirty() {
    if (g_engine.TakeDirty()) {
        SaveActions(g_engine, g_actionsPath);
        w32::Log("actions saved");
    }
}
void OnFrame() {
    double t = w32::Now();
    cursorfix::TickFromInput();
    inject::Tick();
    AutoKeyboardTick(t);
    g_engine.Tick(t);
    if (t - g_lastSave > 1.0) { g_lastSave = t; SaveIfDirty(); }
    if (t - g_lastDiag > 5.0) {
        g_lastDiag = t;
        static LONG lm = 0, lk = 0;
        if (g_nMouseBlocked != lm || inputgate::BlockedEvents() != lk) {
            w32::Log("KHA OS capture: hub=%d mouse calls hidden=%ld | game receivers patched=%ld events hidden from the game=%ld",
                     cursorfix::HubOpen() ? 1 : 0, (long)g_nMouseBlocked, inputgate::PatchedSinks(), inputgate::BlockedEvents());
            lm = g_nMouseBlocked; lk = inputgate::BlockedEvents();
        }
    }
}
bool BlockMouse() {
    if (!g_cfg.blockMouse || !cursorfix::MouseCaptured()) return false;
    InterlockedIncrement(&g_nMouseBlocked);
    return true;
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
                if (diff & m) { Feed(kGamepadBase + m, (b & m) != 0); vk::PadButton(m, (b & m) != 0); }
            }
            g_prevPad = b;
        }
        bool lt = st->Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
        bool rt = st->Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
        if (lt != g_prevLT) { g_prevLT = lt; Feed(kGamepadBase + 9, lt); vk::PadButton(9, lt); }
        if (rt != g_prevRT) { g_prevRT = rt; Feed(kGamepadBase + 10, rt); vk::PadButton(10, rt); }
        vk::PadSticks(st->Gamepad.sThumbLX, st->Gamepad.sThumbLY);
        OnFrame();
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

}  // namespace

// ------------------------------------------------------------------ shared with the page
namespace imshared {
imcore::Engine& GetEngine() { return g_engine; }
Config GetConfig() {
    EnterCriticalSection(&g_cfgLock);
    Config c = g_cfg;
    LeaveCriticalSection(&g_cfgLock);
    return c;
}
void SetConfig(const Config& c) {
    EnterCriticalSection(&g_cfgLock);
    Apply(c);
    SaveSettingsFile(c);
    LeaveCriticalSection(&g_cfgLock);
}
std::vector<Line> RecentLines() {
    std::vector<Line> out;
    double now = w32::Now();
    EnterCriticalSection(&g_lineLock);
    for (auto& l : g_lines) out.push_back({now - l.t, l.s});
    LeaveCriticalSection(&g_lineLock);
    return out;
}
HudSnapshot GetHudSnapshot(float keep) {
    HudSnapshot o;
    {
        EnterCriticalSection(&g_cfgLock);
        const bool hide = g_cfg.hudHideInMenus;
        char ignore[400]; snprintf(ignore, sizeof(ignore), "%s", g_cfg.hudHideMenus);
        LeaveCriticalSection(&g_cfgLock);
        if (hide) o.menuOpen = menuwatch::AnyBlockingMenuOpen(ignore);
    }
    double now = w32::Now();
    EnterCriticalSection(&g_hudLock);
    o.held = g_held;
    for (auto& p : g_presses) if (now - p.t <= keep) o.presses.push_back({p.code, (float)(now - p.t)});
    for (auto& a : g_acts) if (now - a.t <= keep) o.actions.push_back({a.name, a.released, (float)(now - a.t)});
    for (auto& t : g_toasts) if (now - t.t < 3.0) o.toasts.push_back({t.text, (float)(now - t.t)});
    o.typing = inputgate::Typing();
    LeaveCriticalSection(&g_hudLock);
    return o;
}
void MonitorTouch() { g_monitorUntil = w32::Now() + 1.5; }
bool HudEnabled() { return g_hudOn != 0; }
bool HudNeedsDraw() { return g_hudOn != 0 || inputgate::Typing() || vk::IsOpen() || w32::Now() < g_drawUntil; }
void ShowToast(const std::string& text) {
    EnterCriticalSection(&g_hudLock);
    g_toasts.push_back({text, w32::Now()});
    while (g_toasts.size() > 4) g_toasts.pop_front();
    g_drawUntil = w32::Now() + 3.2;
    LeaveCriticalSection(&g_hudLock);
}
bool TypingActive() { return inputgate::Typing(); }
std::string OpenMenusText() { return menuwatch::OpenMenusText(); }
void SetTyping(bool on, bool quiet) {
    if (inputgate::Typing() == on) return;
    inputgate::SetTyping(on);
    if (on) { inject::ReleaseAll(); g_fxHeld.clear(); }  // typing: nothing stays pressed
    if (!quiet) ShowToast(on ? "Typing mode ON" : "Typing mode OFF");
    w32::Log("typing mode %s", on ? "ON" : "OFF");
}
void NoteExternal(const std::string& text) { PushLine(text); }
}  // namespace imshared

extern "C" {

__declspec(dllexport) bool SKSEPlugin_Query(const SKSEInterface* skse, PluginInfo* info) {
    info->infoVersion = 1; info->name = "InputManager"; info->version = 1;
    return !skse->isEditor && skse->runtimeVersion == kRuntime_1_9_32;
}

__declspec(dllexport) bool SKSEPlugin_Load(const SKSEInterface* skse) {
    InitializeCriticalSection(&g_cbLock);
    InitializeCriticalSection(&g_cfgLock);
    InitializeCriticalSection(&g_lineLock);
    InitializeCriticalSection(&g_hudLock);
    g_locksReady = true;
    g_dir = w32::ModuleDir(g_self) + "\\InputManager";
    CreateDirectoryA(g_dir.c_str(), nullptr);
    w32::LogPath() = g_dir + "\\InputManager.log";
    remove(w32::LogPath().c_str());
    w32::Log("--- Input Manager LE 0.10.0 ---");
    g_settingsPath = g_dir + "\\Settings.ini";
    g_actionsPath = g_dir + "\\Actions.ini";
    {
        imshared::Config c = LoadSettingsFile();
        EnterCriticalSection(&g_cfgLock);
        Apply(c);
        LeaveCriticalSection(&g_cfgLock);
        w32::Log("settings: hold=%.2f tapWindow=%.2f unifiedCursor=%d", c.hold, c.tapWindow, c.unifiedCursor ? 1 : 0);
    }
    if (LoadActions(g_engine, g_actionsPath)) w32::Log("%d action(s) loaded", (int)g_engine.ActionCount());
    g_engine.SetSink(Dispatch);
    papyrus::Init(skse);

    w32::DiCallbacks cb;
    cb.onKeyboardState = OnKeyboardState; cb.onMouseState = OnMouseState; cb.onData = OnData;
    cb.blockMouse = BlockMouse; cb.onFrame = OnFrame;
    cb.injectKeyboardState = inject::ApplyState; cb.injectKeyboardData = inject::AppendData;
    w32::InstallDirectInputHooks(cb);
    if (HANDLE t = CreateThread(nullptr, 0, XInputInstaller, nullptr, 0, nullptr)) CloseHandle(t);
    khaospage::Init();
    d3dhud::Start();
    cursorfix::Start();
    inputgate::Config gc;
    gc.blockKey = g_blockKey; gc.blockMouse = g_cfg.blockMouse; gc.blockPadNav = g_cfg.blockPadNav; gc.blockPadConfirm = g_cfg.blockPadConfirm;
    gc.captured = [] { return cursorfix::MouseCaptured(); };
    gc.keysCaptured = [] { return cursorfix::HubOnlyCaptured(); };
    inputgate::Start(gc);
    return true;
}

// For Mouse Mode: is one of the menus that count (the HideMenus list) open?
__declspec(dllexport) bool InputManager_IsMenuOpen() {
    static double next = 0; static bool cached = false;
    const double t = w32::Now();
    if (t < next) return cached;
    next = t + 0.1;
    cached = menuwatch::AnyBlockingMenuOpen(imshared::GetConfig().hudHideMenus);
    return cached;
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
