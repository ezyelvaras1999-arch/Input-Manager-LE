// "Unified cursor" module. While the KHA OS hub is open:
//   * the Windows cursor is shown (KHAOS.dll calls SetCursor(NULL) over the game window; the null is
//     replaced by the arrow) and the ShowCursor counter is balanced when the hub closes;
//   * the game does not receive the mouse, so its own cursor does not move behind the hub.
// Needs the exact KHAOS.dll it was analysed against (checked by timestamp and image size).
#include "CursorFix.h"
#include "Win32Hooks.h"
#include <tlhelp32.h>

namespace cursorfix {
namespace {
const DWORD kTimestamp = 0x6AF616AE, kImageSize = 0xEF000, kRvaHubOpen = 0xE09B1;
uint8_t* volatile g_khaos = nullptr;
using IsOpenFn = bool (*)();
IsOpenFn g_panels[64];
volatile LONG g_panelCount = 0;
volatile LONG g_enabled = 1;

using SetCursorFn = HCURSOR(WINAPI*)(HCURSOR);
SetCursorFn g_origSetCursor = nullptr;

HCURSOR WINAPI HookSetCursor(HCURSOR c) {
    if (!c && HubOpen()) { static HCURSOR arrow = LoadCursorA(nullptr, (LPCSTR)IDC_ARROW); c = arrow; }
    return g_origSetCursor(c);
}

bool HookImport(uint8_t* base, const char* name, void* hook, void** original) {
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); d->Name; ++d) {
        auto names = (IMAGE_THUNK_DATA*)(base + d->OriginalFirstThunk);
        auto slots = (IMAGE_THUNK_DATA*)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto by = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
            if (strcmp((const char*)by->Name, name)) continue;
            *original = (void*)slots->u1.Function;
            return w32::Patch((void*)&slots->u1.Function, &hook, sizeof(void*));
        }
    }
    return false;
}

void ScanPanels() {  // other KHA OS plugins export KHAOS_IsMenuOpen
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (s == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32 m = {}; m.dwSize = sizeof(m);
    LONG n = 0;
    for (BOOL ok = Module32First(s, &m); ok && n < 64; ok = Module32Next(s, &m))
        if ((uint8_t*)m.hModule != g_khaos)
            if (auto fn = (IsOpenFn)GetProcAddress(m.hModule, "KHAOS_IsMenuOpen")) g_panels[n++] = fn;
    InterlockedExchange(&g_panelCount, n);
    CloseHandle(s);
}

DWORD WINAPI Worker(void*) {
    HMODULE h = nullptr;
    for (int i = 0; i < 1200 && !h; ++i) { h = GetModuleHandleA("KHAOS.dll"); if (!h) Sleep(100); }
    if (!h) { w32::Log("CursorFix: KHAOS.dll not loaded, module idle"); return 0; }
    auto base = (uint8_t*)h;
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != kTimestamp || nt->OptionalHeader.SizeOfImage != kImageSize) {
        w32::Log("CursorFix: KHAOS.dll is a different build (timestamp=0x%08lX size=0x%lX): module disabled",
                 (unsigned long)nt->FileHeader.TimeDateStamp, (unsigned long)nt->OptionalHeader.SizeOfImage);
        return 0;
    }
    g_khaos = base;
    w32::Log(HookImport(base, "SetCursor", (void*)HookSetCursor, (void**)&g_origSetCursor)
                 ? "CursorFix: KHAOS SetCursor intercepted" : "CursorFix: could not intercept SetCursor");
    // The game itself also calls SetCursor(NULL) (menus, WM_SETCURSOR): the cursor vanished for moments.
    // The slot is already chained to the same original, so both hooks can share it.
    SetCursorFn gameOrig = nullptr;
    if (w32::IatHook(GetModuleHandleA(nullptr), "user32", "SetCursor", 0, (void*)HookSetCursor, (void**)&gameOrig)) {
        if (!g_origSetCursor) g_origSetCursor = gameOrig;
        w32::Log("CursorFix: game SetCursor intercepted");
    } else {
        w32::Log("CursorFix: the game does not import SetCursor by name (only the per-frame check applies)");
    }
    Sleep(10000);  // let the other plugins load
    ScanPanels();
    return 0;
}

DWORD g_uiThread = 0;
bool g_wasOpen = false;
int g_added = 0;
}  // namespace

bool HubOpen() { uint8_t* k = g_khaos; return g_enabled && k && k[kRvaHubOpen]; }

bool MouseCaptured() {
    if (!g_enabled) return false;
    if (HubOpen()) return true;
    for (LONG i = 0; i < g_panelCount; ++i) if (g_panels[i]()) return true;
    return false;
}

// The ShowCursor counter is per thread: only the game's input thread may touch it.
void FrameTick() {
    DWORD me = GetCurrentThreadId();
    if (!g_uiThread) g_uiThread = me;
    if (me != g_uiThread) return;
    bool open = HubOpen();
    if (open) {
        for (int i = 0; i < 32; ++i) {
            CURSORINFO ci = {}; ci.cbSize = sizeof(ci);
            if (!GetCursorInfo(&ci) || (ci.flags & CURSOR_SHOWING)) break;
            ShowCursor(TRUE); ++g_added;
        }
        CURSORINFO ci = {}; ci.cbSize = sizeof(ci);
        if (GetCursorInfo(&ci) && !ci.hCursor) {  // visible counter but no shape: something called SetCursor(NULL)
            static HCURSOR arrow = LoadCursorA(nullptr, (LPCSTR)IDC_ARROW);
            SetCursor(arrow);
        }
    } else if (g_wasOpen) {
        while (g_added > 0) { ShowCursor(FALSE); --g_added; }
    }
    g_wasOpen = open;
}

void SetEnabled(bool on) { g_enabled = on ? 1 : 0; }

void Start() {
    if (HANDLE t = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr)) CloseHandle(t);
}

}  // namespace cursorfix
