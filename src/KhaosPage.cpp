// Input Manager LE - settings page hosted inside KHA OS.
//
// KHA OS plugin contract (v2), re-declared here as plain function exports: KHAOS_Query / SetHosted /
// ToggleMenu / IsMenuOpen / RenderFrame / ProcessWndProc. The page owns a private Dear ImGui context and
// DX9 backend, nothing ImGui crosses into KHA OS. Same approach as the QuickLoot IE LE bridge.
//
// Threads: KHA OS calls the window procedure and the frame from different threads, and SetCapture can
// re-enter, so every use of the context is under one recursive lock.
// Copyright (C) 2026. GPL-3.0-or-later.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "CursorFix.h"
#include "ImShared.h"
#include "D3DHud.h"
#include "HudView.h"
#include "InputGate.h"
#include "MenuWatch.h"
#include "VKeyboard.h"
#include "KhaosPage.h"
#include "imgui.h"
#include "backends/imgui_impl_dx9.h"
#include "backends/imgui_impl_win32.h"
#include <windows.h>
#include <d3d9.h>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <cstring>
#include <string>
#include <vector>

#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL 0x020E
#endif
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

using namespace imcore;

namespace {

// ---- plugin contract ----
struct KHAOS_PluginInfo {
    unsigned int apiVersion, structSize, flags;
    const char *pluginId, *displayName, *category, *dllName, *originalHotkey, *description;
};
constexpr unsigned kApiVersion = 2, kApiVersionMin = 1;

volatile LONG s_hosted = 0, s_open = 0;
CRITICAL_SECTION s_lock;
bool s_lockReady = false;
ImGuiContext* s_context = nullptr;
void* s_hwnd = nullptr;
void* s_device = nullptr;
bool s_backends = false, s_failed = false;
int s_faults = 0;

// ---- page state ----
int s_selected = -1;
enum Capture { kNone = 0, kPcMain = 1, kPcMod = 2, kFxKey = 3 };
int s_capture = kNone;
int s_captureFx = -1;  // which effect the key is being chosen for
char s_newName[96] = "";
char s_renameBuf[96] = "";
int s_renameFor = -2;
std::string s_message;       // last validation / result message
float s_messageAge = 0;
imshared::Config s_cfg;
bool s_cfgLoaded = false;

struct Named { const char* name; int value; };
const Named kStates[] = {{"Ignored", 0}, {"Tap", 1}, {"Hold", 2}, {"Press", 4}};
const Named kPad[] = {
    {"D-pad up", 0x0001}, {"D-pad down", 0x0002}, {"D-pad left", 0x0004}, {"D-pad right", 0x0008},
    {"Start", 0x0010}, {"Back", 0x0020}, {"Left stick click", 0x0040}, {"Right stick click", 0x0080},
    {"Left bumper (LB)", 0x0100}, {"Right bumper (RB)", 0x0200}, {"A", 0x1000}, {"B", 0x2000}, {"X", 0x4000}, {"Y", 0x8000},
    {"Left trigger (LT)", 9}, {"Right trigger (RT)", 10}};
const char* kMouse[] = {"Left mouse", "Right mouse", "Middle mouse", "Mouse 4", "Mouse 5", "Mouse 6", "Mouse 7", "Mouse 8", "Wheel up", "Wheel down"};

const Named kEffects[] = {
    {"Toggle typing mode", kEffectToggleTyping}, {"Typing mode while held", kEffectTypingWhileHeld},
    {"Toggle key monitor", kEffectToggleMonitor}, {"Show a message", kEffectMessage}, {"Send a keyboard key", kEffectSendKey},
    {"Toggle virtual keyboard", kEffectToggleKeyboard}};
constexpr int kEffectCount = 6;
int EffectIndex(int type) { for (int i = 0; i < kEffectCount; ++i) if (kEffects[i].value == type) return i; return 0; }

int StateIndex(int v) { for (int i = 0; i < 4; ++i) if (kStates[i].value == v) return i; return 0; }

std::string KeyName(uint32_t code) {
    if (code == 0) return "none";
    if (code >= kGamepadBase) {
        const uint32_t m = code - kGamepadBase;
        for (auto& p : kPad) if ((uint32_t)p.value == m) return p.name;
        char b[32]; snprintf(b, sizeof(b), "pad 0x%X", m); return b;
    }
    if (code >= kMouseBase) { uint32_t i = code - kMouseBase; return i < 10 ? kMouse[i] : "mouse ?"; }
    LONG lParam = (LONG)((code & 0x7F) << 16);
    if (code & 0x80) lParam |= (1 << 24);
    wchar_t w[64] = {};
    char out[192] = {};
    if (GetKeyNameTextW(lParam, w, 64) > 0 && WideCharToMultiByte(CP_UTF8, 0, w, -1, out, sizeof(out), nullptr, nullptr) > 0) return out;
    char b[32]; snprintf(b, sizeof(b), "key 0x%02X", code); return b;
}

std::string Summary(const DeviceMapping& d) {
    if (d.mainKey == 0 || d.mainAction == 0) return "-";
    std::string s;
    if (d.modKey) s = KeyName(d.modKey) + " + ";
    s += KeyName(d.mainKey);
    s += " (";
    s += kStates[StateIndex(d.mainAction)].name;
    if (d.mainAction == 1 && d.mainTaps > 1) s += " x" + std::to_string(d.mainTaps);
    s += ")";
    return s;
}

void Say(const std::string& m) { s_message = m; s_messageAge = 0; }
void Section(const char* t) { ImGui::Spacing(); ImGui::SeparatorText(t); }

// Writes the mapping if it does not collide with another action.
bool Commit(int id, const Mapping& m) {
    Engine& e = imshared::GetEngine();
    for (int pad = 0; pad < 2; ++pad) {
        int c = e.FindConflict(id, m, pad != 0);
        if (c >= 0) { Say(std::string("Not applied: ") + (pad ? "that gamepad" : "that keyboard / mouse") + " mapping is already used by \"" + e.ActionName(c) + "\"."); return false; }
    }
    if (!e.SetMapping(id, m)) { Say("Could not apply the mapping."); return false; }
    s_message.clear();
    return true;
}

// Applies a captured key to the selected action; `code` 0 clears.
void ApplyCapture(int code) {
    Engine& e = imshared::GetEngine();
    Mapping m;
    if (s_capture == kFxKey && code >= 256) return;  // the effect sends keyboard keys only
    if (s_selected >= 0 && e.GetMapping(s_selected, m)) {
        if (s_capture == kFxKey) {
            if (s_captureFx >= 0 && s_captureFx < (int)m.effects.size()) m.effects[(size_t)s_captureFx].code = code;
        } else {
            if (s_capture == kPcMain) m.pc.mainKey = (uint32_t)code; else m.pc.modKey = (uint32_t)code;
            if (s_capture == kPcMain && m.pc.mainKey && m.pc.mainAction == 0) m.pc.mainAction = 4;  // a key without a state would do nothing
        }
        Commit(s_selected, m);
    }
    s_capture = kNone;
}

// ------------------------------------------------------------------ pages
bool StateCombo(const char* label, int& value) {
    int idx = StateIndex(value);
    bool changed = false;
    ImGui::SetNextItemWidth(110);
    if (ImGui::BeginCombo(label, kStates[idx].name)) {
        for (int i = 0; i < 4; ++i)
            if (ImGui::Selectable(kStates[i].name, i == idx)) { value = kStates[i].value; changed = true; }
        ImGui::EndCombo();
    }
    return changed;
}

bool PadCombo(const char* label, uint32_t& code, const char* none) {
    const char* shown = none;
    for (auto& p : kPad) if (code == kGamepadBase + (uint32_t)p.value) shown = p.name;
    bool changed = false;
    ImGui::SetNextItemWidth(170);
    if (ImGui::BeginCombo(label, shown)) {
        if (ImGui::Selectable(none, code == 0)) { code = 0; changed = true; }
        for (auto& p : kPad)
            if (ImGui::Selectable(p.name, code == kGamepadBase + (uint32_t)p.value)) { code = kGamepadBase + (uint32_t)p.value; changed = true; }
        ImGui::EndCombo();
    }
    return changed;
}

void CaptureButton(const char* id, uint32_t code, int which, const char* none) {
    char label[160];
    std::string n = code ? KeyName(code) : std::string(none);
    snprintf(label, sizeof(label), "%s##%s", s_capture == which ? "press a key..." : n.c_str(), id);
    if (ImGui::Button(label, ImVec2(170, 0))) s_capture = which;
}

void ActionEditor(int id) {
    Engine& e = imshared::GetEngine();
    Mapping m;
    if (!e.GetMapping(id, m)) return;
    bool changed = false;

    if (s_renameFor != id) { snprintf(s_renameBuf, sizeof(s_renameBuf), "%s", e.ActionName(id).c_str()); s_renameFor = id; }
    ImGui::SetNextItemWidth(260);
    ImGui::InputText("##rename", s_renameBuf, sizeof(s_renameBuf));
    ImGui::SameLine();
    if (ImGui::Button("Rename")) {
        if (!e.RenameAction(id, s_renameBuf)) Say("The name is empty or already used by another action.");
        else s_message.clear();
    }

    Section("Keyboard and mouse");
    ImGui::TextDisabled("Click a button, then press the key / mouse button (Esc cancels, Backspace clears).");
    ImGui::AlignTextToFramePadding(); ImGui::Text("Key"); ImGui::SameLine(110);
    CaptureButton("pcmain", m.pc.mainKey, kPcMain, "none");
    ImGui::SameLine(); if (StateCombo("##pcmainstate", m.pc.mainAction)) changed = true;
    if (m.pc.mainAction == 1) {
        ImGui::SameLine(); ImGui::SetNextItemWidth(90);
        if (ImGui::InputInt("taps##pcmain", &m.pc.mainTaps, 1, 1)) { if (m.pc.mainTaps < 1) m.pc.mainTaps = 1; if (m.pc.mainTaps > 6) m.pc.mainTaps = 6; changed = true; }
    }
    ImGui::AlignTextToFramePadding(); ImGui::Text("Modifier"); ImGui::SameLine(110);
    CaptureButton("pcmod", m.pc.modKey, kPcMod, "no modifier");
    ImGui::SameLine(); if (StateCombo("##pcmodstate", m.pc.modAction)) changed = true;
    if (m.pc.modAction == 1) {
        ImGui::SameLine(); ImGui::SetNextItemWidth(90);
        if (ImGui::InputInt("taps##pcmod", &m.pc.modTaps, 1, 1)) { if (m.pc.modTaps < 1) m.pc.modTaps = 1; if (m.pc.modTaps > 6) m.pc.modTaps = 6; changed = true; }
    }
    if (ImGui::SmallButton("Clear keyboard / mouse")) { m.pc = DeviceMapping{}; changed = true; s_capture = kNone; }

    Section("Gamepad");
    ImGui::AlignTextToFramePadding(); ImGui::Text("Button"); ImGui::SameLine(110);
    if (PadCombo("##padmain", m.pad.mainKey, "none")) changed = true;
    ImGui::SameLine(); if (StateCombo("##padmainstate", m.pad.mainAction)) changed = true;
    if (m.pad.mainAction == 1) {
        ImGui::SameLine(); ImGui::SetNextItemWidth(90);
        if (ImGui::InputInt("taps##padmain", &m.pad.mainTaps, 1, 1)) { if (m.pad.mainTaps < 1) m.pad.mainTaps = 1; if (m.pad.mainTaps > 6) m.pad.mainTaps = 6; changed = true; }
    }
    ImGui::AlignTextToFramePadding(); ImGui::Text("Modifier"); ImGui::SameLine(110);
    if (PadCombo("##padmod", m.pad.modKey, "no modifier")) changed = true;
    ImGui::SameLine(); if (StateCombo("##padmodstate", m.pad.modAction)) changed = true;
    if (m.pad.modAction == 1) {
        ImGui::SameLine(); ImGui::SetNextItemWidth(90);
        if (ImGui::InputInt("taps##padmod", &m.pad.modTaps, 1, 1)) { if (m.pad.modTaps < 1) m.pad.modTaps = 1; if (m.pad.modTaps > 6) m.pad.modTaps = 6; changed = true; }
    }
    if (ImGui::SmallButton("Clear gamepad")) { m.pad = DeviceMapping{}; changed = true; }

    Section("Timings");
    bool custom = m.useCustomTimings;
    if (ImGui::Checkbox("Custom timings for this action", &custom)) { m.useCustomTimings = custom; changed = true; }
    if (m.useCustomTimings) {
        float h = m.holdDuration, w = m.tapWindow;
        if (ImGui::SliderFloat("Hold time", &h, 0.1f, 2.0f, "%.2f s", ImGuiSliderFlags_NoInput)) { m.holdDuration = h; changed = true; }
        if (ImGui::SliderFloat("Tap window", &w, 0.1f, 1.0f, "%.2f s", ImGuiSliderFlags_NoInput)) { m.tapWindow = w; changed = true; }
    } else {
        ImGui::TextDisabled("Uses the global times from the Settings tab.");
    }

    Section("Used by");
    size_t n = e.ListenerCount(id);
    if (n == 0) ImGui::TextDisabled("No mod listens to this action yet.");
    for (size_t i = 0; i < n; ++i) ImGui::BulletText("%s", e.ListenerMod(id, i).c_str());

    Section("When it fires");
    ImGui::TextDisabled("What this action does by itself, besides telling the mods that listen to it.");
    for (size_t i = 0; i < m.effects.size(); ++i) {
        ImGui::PushID((int)(1000 + i));
        const int idx = EffectIndex(m.effects[i].type);
        ImGui::SetNextItemWidth(210);
        if (ImGui::BeginCombo("##fx", kEffects[idx].name)) {
            for (int j = 0; j < kEffectCount; ++j)
                if (ImGui::Selectable(kEffects[j].name, j == idx)) { m.effects[i].type = kEffects[j].value; changed = true; }
            ImGui::EndCombo();
        }
        if (m.effects[i].type == kEffectMessage) {
            char buf[96]; snprintf(buf, sizeof(buf), "%s", m.effects[i].text.c_str());
            ImGui::SameLine(); ImGui::SetNextItemWidth(280);
            if (ImGui::InputText("##fxtext", buf, sizeof(buf))) { m.effects[i].text = buf; changed = true; }
        }
        ImGui::SameLine();
        const bool remove = ImGui::SmallButton("remove");
        if (m.effects[i].type == kEffectSendKey) {
            ImGui::Indent(22.0f);
            ActionEffect& fx = m.effects[i];
            char label[160];
            snprintf(label, sizeof(label), "%s##fxkey", (s_capture == kFxKey && s_captureFx == (int)i) ? "press a key..." : (fx.code ? KeyName((uint32_t)fx.code).c_str() : "choose the key to send"));
            if (ImGui::Button(label, ImVec2(190, 0))) { s_capture = kFxKey; s_captureFx = (int)i; }
            bool sh = fx.mods & kModShift, ct = fx.mods & kModCtrl, al = fx.mods & kModAlt;
            ImGui::SameLine(); if (ImGui::Checkbox("Shift", &sh)) { fx.mods = (fx.mods & ~kModShift) | (sh ? kModShift : 0); changed = true; }
            ImGui::SameLine(); if (ImGui::Checkbox("Ctrl", &ct)) { fx.mods = (fx.mods & ~kModCtrl) | (ct ? kModCtrl : 0); changed = true; }
            ImGui::SameLine(); if (ImGui::Checkbox("Alt", &al)) { fx.mods = (fx.mods & ~kModAlt) | (al ? kModAlt : 0); changed = true; }
            const char* modes[] = {"While held", "Short press"};
            ImGui::SetNextItemWidth(140);
            if (ImGui::Combo("##fxmode", &fx.mode, modes, 2)) changed = true;
            if (fx.mode == kSendPulse) {
                ImGui::SameLine(); ImGui::SetNextItemWidth(150);
                if (ImGui::SliderInt("ms##fxms", &fx.ms, 40, 600)) changed = true;
                ImGui::SetNextItemWidth(150);
                if (ImGui::SliderInt("wait before (ms)##fxdelay", &fx.delay, 0, 2000)) changed = true;
                ImGui::TextDisabled("Several \"Send a keyboard key\" effects with different waits make a short key sequence.");
            }
            ImGui::Unindent(22.0f);
        }
        ImGui::PopID();
        if (remove) { m.effects.erase(m.effects.begin() + (long)i); changed = true; if (s_capture == kFxKey) s_capture = kNone; break; }
    }
    if (m.effects.size() < 8 && ImGui::Button("Add effect")) { m.effects.push_back({kEffectToggleTyping, ""}); changed = true; }
    ImGui::TextDisabled("\"Send a keyboard key\": the game and other mods see that key as if you pressed it. Use it on a gamepad button / combo to reach mods made for the keyboard.");
    ImGui::TextDisabled("\"Toggle virtual keyboard\": opens the on-screen keyboard (mouse or gamepad) to type into the game's text fields.");
    ImGui::TextDisabled("Typing mode: other mods' hotkeys stop seeing the keyboard, so you can type in a text field. The game still gets the keys.");
    ImGui::TextDisabled("\"while held\" fits a Press or Hold action. Typing-mode actions keep working while typing; everything else is silenced.");

    if (changed) Commit(id, m);

    ImGui::Spacing();
    if (ImGui::Button("Delete this action")) {
        if (e.DeleteAction(id)) { s_selected = -1; s_renameFor = -2; s_message.clear(); }
        else Say("More than one mod listens to this action, so it cannot be deleted.");
    }
}

void PageActions() {
    Engine& e = imshared::GetEngine();
    const int count = (int)e.ActionCount();
    if (s_selected >= count) s_selected = count - 1;

    ImGui::BeginChild("actionlist", ImVec2(230, 0), true);
    for (int i = 0; i < count; ++i) {
        Mapping m; e.GetMapping(i, m);
        ImGui::PushID(i);
        if (ImGui::Selectable(e.ActionName(i).c_str(), s_selected == i)) { s_selected = i; s_capture = kNone; s_renameFor = -2; }
        ImGui::TextDisabled("  PC:  %s", Summary(m.pc).c_str());
        ImGui::TextDisabled("  Pad: %s", Summary(m.pad).c_str());
        ImGui::PopID();
        ImGui::Separator();
    }
    if (count == 0) ImGui::TextDisabled("No actions yet.\nMods create their own,\nor add one below.");
    ImGui::Spacing();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##newname", "new action name", s_newName, sizeof(s_newName));
    if (ImGui::Button("Add action", ImVec2(-1, 0))) {
        int id = e.CreateAction(s_newName);
        if (id < 0) Say("The name is empty or already exists.");
        else { s_selected = id; s_newName[0] = 0; s_renameFor = -2; s_message.clear(); }
    }
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("actionedit", ImVec2(0, 0), false);
    if (s_selected >= 0 && s_selected < (int)e.ActionCount()) ActionEditor(s_selected);
    else ImGui::TextDisabled("Select an action on the left.");
    if (!s_message.empty()) { ImGui::Spacing(); ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.35f, 1.0f), "%s", s_message.c_str()); }
    ImGui::EndChild();
}

void PageSettings() {
    if (!s_cfgLoaded) { s_cfg = imshared::GetConfig(); s_cfgLoaded = true; }
    bool changed = false;
    Section("Timings (all actions, unless they have their own)");
    ImGui::SliderFloat("Hold time", &s_cfg.hold, 0.1f, 2.0f, "%.2f s", ImGuiSliderFlags_NoInput);
    if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
    ImGui::SliderFloat("Tap window", &s_cfg.tapWindow, 0.1f, 1.0f, "%.2f s", ImGuiSliderFlags_NoInput);
    if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;

    Section("While KHA OS is open");
    changed |= ImGui::Checkbox("One cursor (show the Windows cursor, hide it again afterwards)", &s_cfg.unifiedCursor);
    changed |= ImGui::Checkbox("Hide the mouse from the game and its menus", &s_cfg.blockMouse);
    changed |= ImGui::Checkbox("Hide navigation keys from the game (W A S D, arrows)", &s_cfg.blockNavKeys);
    changed |= ImGui::Checkbox("Hide confirm keys from the game (E, Space, Enter)", &s_cfg.blockConfirmKeys);
    changed |= ImGui::Checkbox("Hide gamepad navigation (D-pad, left stick)", &s_cfg.blockPadNav);
    changed |= ImGui::Checkbox("Hide gamepad confirm (A)", &s_cfg.blockPadConfirm);
    ImGui::TextDisabled("KHA OS itself still receives everything; only the game's own input is filtered.");
    ImGui::SetNextItemWidth(300);
    ImGui::InputText("Navigation keys (scan codes)", s_cfg.navKeys, sizeof(s_cfg.navKeys));
    if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
    ImGui::SetNextItemWidth(300);
    ImGui::InputText("Confirm keys (scan codes)", s_cfg.confirmKeys, sizeof(s_cfg.confirmKeys));
    if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
    ImGui::TextDisabled("Comma separated DirectInput scan codes, for example W = 17, Space = 57. The Monitor tab shows the code of a key.");

    Section("On-screen key monitor (HUD)");
    changed |= ImGui::Checkbox("Show the keyboard / mouse monitor while playing", &s_cfg.hudKeyMonitor);
    changed |= ImGui::Checkbox("Always visible (off: only while something is pressed)", &s_cfg.hudAlways);
    changed |= ImGui::Checkbox("Draw the mouse", &s_cfg.hudShowMouse);
    changed |= ImGui::Checkbox("Hide the keyboard / mouse while a game menu is open", &s_cfg.hudHideInMenus);
    if (s_cfg.hudHideInMenus) {
        ImGui::SetNextItemWidth(430);
        ImGui::InputText("Menus that hide it##hidemenus", s_cfg.hudHideMenus, sizeof(s_cfg.hudHideMenus));
        if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
        menuwatch::AnyBlockingMenuOpen(s_cfg.hudHideMenus);
        const std::string open = imshared::OpenMenusText();
        ImGui::TextDisabled("Open game menus right now: %s", open.empty() ? "(none)" : open.c_str());
        ImGui::TextDisabled("Only the menus named in the list hide the monitor (mods keep some menus open all the time, so those are not counted). Add the name of any other menu that should.");
    }
    const char* corners[] = {"Top left", "Top right", "Bottom left", "Bottom right"};
    ImGui::SetNextItemWidth(160);
    if (ImGui::Combo("Corner", &s_cfg.hudCorner, corners, 4)) changed = true;
    ImGui::SliderFloat("Size", &s_cfg.hudScale, 0.5f, 3.0f, "%.2f", ImGuiSliderFlags_NoInput);
    if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
    ImGui::SliderFloat("Opacity", &s_cfg.hudOpacity, 0.1f, 1.0f, "%.2f", ImGuiSliderFlags_NoInput);
    if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
    ImGui::TextDisabled("Key rows. Format: offset;code[:label[:width]],code...   Example: 0;15:TAB:1.4,16:Q,17:W,18:E");
    ImGui::TextDisabled("code = scan code (Monitor tab shows it; mouse buttons are 256 = left, 257 = right, 258 = middle). Empty row = unused.");
    for (int i = 0; i < imshared::Config::kHudRows; ++i) {
        char id[24]; snprintf(id, sizeof(id), "Row %d##hudrow%d", i + 1, i);
        ImGui::SetNextItemWidth(430);
        ImGui::InputText(id, s_cfg.hudRows[i], sizeof(s_cfg.hudRows[i]));
        if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
    }
    {   // finding the code of a key (for the rows above and the key lists below)
        imshared::MonitorTouch();
        unsigned code = 0; bool have = false;
        auto lines = imshared::RecentLines();
        for (size_t i = lines.size(); i-- > 0 && !have;) have = sscanf(lines[i].text.c_str(), "input %u", &code) == 1;
        if (have) ImGui::TextDisabled("Last key you pressed: code %u (%s)", code, KeyName(code).c_str());
        else ImGui::TextDisabled("Press any key to see its code here.");
    }
    if (ImGui::Button("Reset key layout")) { for (int i = 0; i < imshared::Config::kHudRows; ++i) s_cfg.ResetRow(i); changed = true; }
    ImGui::TextDisabled("The monitor draws itself in the game; it does not depend on KHA OS and never blocks the game.");

    Section("Virtual keyboard");
    ImGui::TextWrapped("An on-screen keyboard to type into the game's text fields. Open it with an action that has the effect \"Toggle virtual keyboard\" (Actions tab). With the mouse: click the keys. With the gamepad: D-pad or left stick to choose, A types, B backspace, X space, Y shift, LB / RB move the text cursor, LT caps, RT delete, Start enter, Back closes.");
    ImGui::SliderFloat("Keyboard size", &s_cfg.vkScale, 0.5f, 2.5f, "%.2f", ImGuiSliderFlags_NoInput);
    if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
    const char* vkModes[] = {"Keyboard keys (the game may read them as menu keys)", "Keys + characters", "Characters sent to the window (recommended)"};
    ImGui::SetNextItemWidth(430);
    if (ImGui::Combo("How it types", &s_cfg.vkTextMode, vkModes, 3)) changed = true;
    ImGui::TextDisabled("Characters work like real typing. Backspace, Enter and the arrows are always sent as keys.");
    const char* autoModes[] = {"Never (open it with an action)", "Only while you use the gamepad", "Always"};
    ImGui::SetNextItemWidth(330);
    if (ImGui::Combo("Open by itself when a text field is selected", &s_cfg.vkAutoOpen, autoModes, 3)) changed = true;
    ImGui::TextDisabled("It closes by itself when you leave the field. If you close it by hand it stays closed until the next field.");
    if (ImGui::Button(vk::IsOpen() ? "Close the virtual keyboard" : "Open the virtual keyboard now")) vk::Toggle();

    Section("Typing mode");
    changed |= ImGui::Checkbox("Switch typing mode on by itself while a text field is selected", &s_cfg.autoTyping);
    ImGui::TextWrapped("While typing mode is on, the hotkeys of other mods (Papyrus OnKeyDown and plugins' own) stop seeing the keyboard, and Input Manager actions stay quiet except the typing-mode ones. The game and KHA OS still get every key, so text fields work. A \"TYPING MODE\" label shows on the screen.");
    ImGui::TextWrapped("To use it, give an action the effect \"Toggle typing mode\" (Actions tab, \"When it fires\") and choose its key.");
    if (ImGui::Button(imshared::TypingActive() ? "Switch typing mode OFF now" : "Switch typing mode ON now")) imshared::SetTyping(!imshared::TypingActive());

    Section("Diagnostics");
    changed |= ImGui::Checkbox("Send Papyrus mod events when an action fires (InputManager_ActionTriggered / _ActionReleased)", &s_cfg.papyrusEvents);
    changed |= ImGui::Checkbox("Write every action event to InputManager.log", &s_cfg.logEvents);

    if (changed) imshared::SetConfig(s_cfg);
}

void PageAbout() {
    Section("Input Manager LE");
    ImGui::TextWrapped("Port of Input Manager to Skyrim Legendary Edition. Actions combine keys, taps, holds and modifiers for keyboard, mouse and gamepad; mods listen to them through the Input Manager API.");
    ImGui::TextWrapped("Changes are saved to Data\\SKSE\\Plugins\\InputManager\\Actions.ini and Settings.ini as you make them.");
    Section("Status");
    ImGui::Text("KHA OS hub open:                 %s", cursorfix::HubOpen() ? "yes" : "no");
    ImGui::Text("Game input receivers filtered:   %ld", inputgate::PatchedSinks());
    ImGui::Text("Other mods' receivers (typing):  %ld", inputgate::PatchedThirdParty());
    ImGui::Text("Events hidden:                   %ld", inputgate::BlockedEvents());
    ImGui::Text("Actions:                         %u", (unsigned)imshared::GetEngine().ActionCount());
    Section("Not in this version");
    ImGui::BulletText("Motions and gestures");
    ImGui::BulletText("Papyrus mod events (native plugins use the API callback)");
}

void DrawWindow(bool* open) {
    ImGui::SetNextWindowSize(ImVec2(760.0f, 560.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(80.0f, 80.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Input Manager LE", open)) {
        if (ImGui::BeginTabBar("im_pages")) {
            if (ImGui::BeginTabItem("Actions"))  { PageActions();  ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Settings")) { PageSettings(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("About"))    { PageAbout();    ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

// ------------------------------------------------------------------ frame
void ShutdownBackends() {
    if (s_backends) { ImGui_ImplDX9_Shutdown(); ImGui_ImplWin32_Shutdown(); s_backends = false; }
    s_device = nullptr;
}
bool EnsureContext() {
    if (s_context) return true;
    s_context = ImGui::CreateContext();
    if (!s_context) return false;
    ImGui::SetCurrentContext(s_context);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::StyleColorsDark();
    return true;
}
bool EnsureBackends(void* hwnd, void* device) {
    if (s_backends && s_hwnd == hwnd && s_device == device) return true;
    ShutdownBackends();
    if (!ImGui_ImplWin32_Init(hwnd)) return false;
    if (!ImGui_ImplDX9_Init((IDirect3DDevice9*)device)) { ImGui_ImplWin32_Shutdown(); return false; }
    s_hwnd = hwnd; s_device = device; s_backends = true;
    return true;
}

// ------------------------------------------------------------------ text input
// KHA OS passes window messages to the page, but the game turns keys into text itself and WM_CHAR may never come.
// So the page's text fields are also fed from the key edges the Input Manager sees, converted with the keyboard layout.
struct TextEv { uint32_t dik; bool down; };
CRITICAL_SECTION s_textLock;
bool s_textLockReady = false;
std::deque<TextEv> s_textQ;
bool s_down[256] = {};
bool s_wmChar = false;                     // WM_CHAR does arrive: then characters are not synthesised
uint32_t s_repeatKey = 0;
double s_repeatAt = 0;

ImGuiKey MapDik(uint32_t d) {
    switch (d) {
        case 14: return ImGuiKey_Backspace; case 15: return ImGuiKey_Tab; case 28: return ImGuiKey_Enter; case 156: return ImGuiKey_KeypadEnter;
        case 1: return ImGuiKey_Escape; case 57: return ImGuiKey_Space; case 211: return ImGuiKey_Delete; case 210: return ImGuiKey_Insert;
        case 199: return ImGuiKey_Home; case 207: return ImGuiKey_End; case 201: return ImGuiKey_PageUp; case 209: return ImGuiKey_PageDown;
        case 203: return ImGuiKey_LeftArrow; case 205: return ImGuiKey_RightArrow; case 200: return ImGuiKey_UpArrow; case 208: return ImGuiKey_DownArrow;
        case 30: return ImGuiKey_A; case 46: return ImGuiKey_C; case 47: return ImGuiKey_V; case 45: return ImGuiKey_X; case 21: return ImGuiKey_Y; case 44: return ImGuiKey_Z;
        default: return ImGuiKey_None;
    }
}

void EmitChars(ImGuiIO& io, uint32_t dik, HKL layout) {
    const bool shift = s_down[42] || s_down[54], ctrl = s_down[29] || s_down[157], alt = s_down[56] || s_down[184];
    if (ctrl && !alt) return;                                  // shortcuts, not text
    const UINT scan = dik & 0x7F;
    UINT vk = MapVirtualKeyExW(scan, MAPVK_VSC_TO_VK_EX, layout);
    if (!vk) return;
    BYTE ks[256] = {};
    if (shift) { ks[VK_SHIFT] = 0x80; ks[VK_LSHIFT] = 0x80; }
    if (ctrl) ks[VK_CONTROL] = 0x80;
    if (alt) ks[VK_MENU] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1) ks[VK_CAPITAL] = 0x01;
    wchar_t buf[8] = {};
    int n = ToUnicodeEx(vk, scan, ks, buf, 8, 0x4 /* do not change the keyboard state */, layout);
    for (int i = 0; i < n; ++i)
        if (buf[i] >= 0x20 && buf[i] != 0x7F) io.AddInputCharacterUTF16(buf[i]);
}

void PumpText(ImGuiIO& io, void* hwnd) {
    std::deque<TextEv> q;
    if (s_textLockReady) { EnterCriticalSection(&s_textLock); q.swap(s_textQ); LeaveCriticalSection(&s_textLock); }
    const HKL layout = GetKeyboardLayout(hwnd ? GetWindowThreadProcessId((HWND)hwnd, nullptr) : 0);
    const double now = (double)GetTickCount64() / 1000.0;
    for (const auto& ev : q) {
        if (ev.dik >= 256) continue;
        s_down[ev.dik] = ev.down;
        if (s_capture != kNone && ev.down) {  // choosing a key: the next key press is the answer (also works when KHA OS sends no WM_KEYDOWN)
            if (ev.dik == 1) s_capture = kNone; else ApplyCapture(ev.dik == 14 ? 0 : (int)ev.dik);
            continue;
        }
        ImGuiKey k = MapDik(ev.dik);
        if (k != ImGuiKey_None) io.AddKeyEvent(k, ev.down);
        io.AddKeyEvent(ImGuiMod_Shift, s_down[42] || s_down[54]);
        io.AddKeyEvent(ImGuiMod_Ctrl, s_down[29] || s_down[157]);
        io.AddKeyEvent(ImGuiMod_Alt, s_down[56] || s_down[184]);
        if (ev.down) {
            if (!s_wmChar) EmitChars(io, ev.dik, layout);
            s_repeatKey = ev.dik; s_repeatAt = now + 0.45;
        } else if (ev.dik == s_repeatKey) {
            s_repeatKey = 0;
        }
    }
    if (!s_wmChar && s_repeatKey && s_down[s_repeatKey] && now >= s_repeatAt) {  // holding a letter repeats it
        EmitChars(io, s_repeatKey, layout);
        s_repeatAt = now + 0.035;
    }
}

void FrameBody(void* hwnd, void* device, int w, int h) {
    if (!EnsureContext() || !EnsureBackends(hwnd, device)) { s_failed = true; return; }
    ImGui::SetCurrentContext(s_context);
    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    if (w > 0 && h > 0) ImGui::GetIO().DisplaySize = ImVec2((float)w, (float)h);
    PumpText(ImGui::GetIO(), hwnd);
    ImGui::NewFrame();
    if (s_messageAge < 1e6f) s_messageAge += ImGui::GetIO().DeltaTime;
    bool open = true;
    DrawWindow(&open);
    if (!open) { InterlockedExchange(&s_open, 0); s_capture = kNone; }

    ImGui::EndFrame();
    ImGui::Render();
    ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
    ImGui_ImplDX9_InvalidateDeviceObjects();  // give the device objects back after every frame
}

void RenderFrame(void* hwnd, void* device, int w, int h) {
    if (s_failed || !hwnd || !device) return;
    d3dhud::NoteDevice(device);
    try { FrameBody(hwnd, device, w, h); }
    catch (...) {
        s_capture = kNone;
        if (++s_faults >= 3) { s_failed = true; InterlockedExchange(&s_open, 0); }
    }
}

// Key capture through the window messages: DirectInput scan code = bits 16-23, +0x80 when extended.
bool Capture(unsigned message, std::uintptr_t wParam, std::intptr_t lParam) {
    if (s_capture == kNone) return false;
    int code = 0;
    if (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) {
        if (wParam == VK_ESCAPE) { s_capture = kNone; return true; }
        if (wParam == VK_BACK) code = 0;
        else {
            code = (int)((lParam >> 16) & 0xFF);
            if (lParam & (1 << 24)) code |= 0x80;
            if (!code) return true;
        }
    }
    else if (message == WM_LBUTTONDOWN) code = 256;
    else if (message == WM_RBUTTONDOWN) code = 257;
    else if (message == WM_MBUTTONDOWN) code = 258;
    else if (message == WM_XBUTTONDOWN) code = (HIWORD(wParam) == XBUTTON1) ? 259 : 260;
    else if (message == WM_MOUSEWHEEL) code = ((short)HIWORD(wParam) > 0) ? 264 : 265;
    else return message == WM_KEYUP || message == WM_SYSKEYUP || message == WM_CHAR;

    ApplyCapture(code);
    return true;
}

}  // namespace

namespace khaospage {
bool PageOpen() { return s_open != 0; }
void Init() {
    if (!s_lockReady) { InitializeCriticalSection(&s_lock); s_lockReady = true; }
    if (!s_textLockReady) { InitializeCriticalSection(&s_textLock); s_textLockReady = true; }
    cursorfix::SetPageProbe(PageOpen);
}
void TextKey(uint32_t dik, bool down) {
    if (!s_open || !s_textLockReady || dik >= 256) return;
    EnterCriticalSection(&s_textLock);
    if (s_textQ.size() < 128) s_textQ.push_back({dik, down});
    LeaveCriticalSection(&s_textLock);
}
void Lock() { if (s_lockReady) EnterCriticalSection(&s_lock); }
void Unlock() { if (s_lockReady) LeaveCriticalSection(&s_lock); }
}

// ---------------------------------------------------------------------- exports
extern "C" {

__declspec(dllexport) bool KHAOS_Query(KHAOS_PluginInfo* info) {
    if (!info || info->structSize < sizeof(KHAOS_PluginInfo) || info->apiVersion < kApiVersionMin) return false;
    info->apiVersion = kApiVersion;
    info->structSize = sizeof(KHAOS_PluginInfo);
    info->flags = 0;
    info->pluginId = "inputmanager.le";
    info->displayName = "Input Manager LE";
    info->category = "Input";
    info->dllName = "InputManager.dll";
    info->originalHotkey = "Opened through the KHA-OS hub";
    info->description = "Actions, combos, taps and holds for keyboard, mouse and gamepad; settings for the KHA OS cursor.";
    return true;
}

__declspec(dllexport) void KHAOS_SetHosted(bool hosted) {
    InterlockedExchange(&s_hosted, hosted ? 1 : 0);
    if (!hosted) {
        InterlockedExchange(&s_open, 0);
        s_capture = kNone;
        if (!s_lockReady) return;
        EnterCriticalSection(&s_lock);
        if (s_context) {
            try { ImGui::SetCurrentContext(s_context); ShutdownBackends(); ImGui::DestroyContext(s_context); } catch (...) {}
            s_context = nullptr;
        }
        LeaveCriticalSection(&s_lock);
    }
}

__declspec(dllexport) void KHAOS_ToggleMenu() {
    if (!s_hosted) return;
    InterlockedExchange(&s_open, s_open ? 0 : 1);
    if (!s_open) s_capture = kNone;
}

__declspec(dllexport) bool KHAOS_IsMenuOpen() { return s_open != 0; }

__declspec(dllexport) void KHAOS_RenderFrame(void* hwnd, void* device, int width, int height) {
    if (!s_hosted || !s_open || !s_lockReady) return;
    EnterCriticalSection(&s_lock);
    RenderFrame(hwnd, device, width, height);
    LeaveCriticalSection(&s_lock);
}

__declspec(dllexport) bool KHAOS_ProcessWndProc(void* hwnd, unsigned int message, std::uintptr_t wParam, std::intptr_t lParam) {
    if (!s_hosted || !s_open || !s_lockReady || !s_context || s_failed) return false;
    EnterCriticalSection(&s_lock);  // recursive: SetCapture re-enters on the same thread
    bool result = false;
    try {
        if (Capture(message, wParam, lParam)) result = true;
        else {
            ImGui::SetCurrentContext(s_context);
            if (message == WM_CHAR && wParam >= 0x20 && !s_wmChar) { s_wmChar = true; }
            ImGui_ImplWin32_WndProcHandler((HWND)hwnd, message, (WPARAM)wParam, (LPARAM)lParam);
            const ImGuiIO& io = ImGui::GetIO();
            switch (message) {
                case WM_MOUSEMOVE:
                case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
                case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
                case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
                case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: result = io.WantCaptureMouse; break;
                case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: case WM_CHAR: result = io.WantCaptureKeyboard; break;
                default: break;
            }
        }
    } catch (...) { result = false; }
    LeaveCriticalSection(&s_lock);
    return result;
}

}  // extern "C"
