// "Unified cursor" module. While the KHA OS hub is open:
//   * the Windows cursor is shown (KHAOS.dll calls SetCursor(NULL) over the game window; the null is
//     replaced by the arrow) and the ShowCursor counter is balanced when the hub closes;
//   * when the hub closes the cursor is hidden again (the game never shows the Windows cursor itself);
//   * the game does not see the mouse: DirectInput (Win32Hooks), window messages (this file, as the
//     outermost window procedure, after KHA OS has had its turn) and the game's own GetCursorPos /
//     SetCursorPos calls (frozen / ignored).
// The state changes run on the game window's thread: the ShowCursor counter and SetCursor are per thread.
// Needs the exact KHAOS.dll it was analysed against (checked by timestamp and image size).
#include "CursorFix.h"
#include "Win32Hooks.h"
#include <tlhelp32.h>

namespace cursorfix {
namespace {
const DWORD kTimestamp = 0x6AF616AE, kImageSize = 0xEF000, kRvaHubOpen = 0xE09B1;
const UINT kTickMsg = WM_APP + 0x4D1;

uint8_t* volatile g_khaos = nullptr;
using IsOpenFn = bool (*)();
IsOpenFn g_panels[64];
volatile LONG g_panelCount = 0;
volatile LONG g_enabled = 1, g_restoreHidden = 1;
bool (*g_pageProbe)() = nullptr;
volatile LONG g_extra = 0;

HWND g_hwnd = nullptr;
WNDPROC g_prevProc = nullptr;
bool g_unicode = false;

using SetCursorFn = HCURSOR(WINAPI*)(HCURSOR);
SetCursorFn g_origSetCursor = nullptr;
HCURSOR WINAPI HookSetCursor(HCURSOR c) {
    if (!c && (HubOpen() || g_extra)) { static HCURSOR arrow = LoadCursorA(nullptr, (LPCSTR)IDC_ARROW); c = arrow; }
    return g_origSetCursor(c);
}

// The game reads / recentres the Windows cursor itself: hide that while KHA OS owns the mouse.
using GetCursorPosFn = BOOL(WINAPI*)(LPPOINT);
using SetCursorPosFn = BOOL(WINAPI*)(int, int);
GetCursorPosFn g_origGetPos = nullptr;
SetCursorPosFn g_origSetPos = nullptr;
POINT g_frozen;
bool g_frozenValid = false;
BOOL WINAPI HookGetCursorPos(LPPOINT p) {
    if (MouseCaptured() && p) {
        if (!g_frozenValid) { g_origGetPos(&g_frozen); g_frozenValid = true; }
        *p = g_frozen;
        return TRUE;
    }
    g_frozenValid = false;
    return g_origGetPos(p);
}
BOOL WINAPI HookSetCursorPos(int x, int y) {
    if (MouseCaptured()) return TRUE;
    return g_origSetPos(x, y);
}

bool HookImport(uint8_t* base, const char* name, void* hook, void** original) {
    return w32::IatHook((HMODULE)base, "", name, 0, hook, original);
}

void ScanPanels() {  // other KHA OS plugins export KHAOS_IsMenuOpen
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (s == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32 m = {}; m.dwSize = sizeof(m);
    LONG n = 0;
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&ScanPanels, &self);
    for (BOOL ok = Module32First(s, &m); ok && n < 64; ok = Module32Next(s, &m))
        if ((uint8_t*)m.hModule != g_khaos && m.hModule != self)
            if (auto fn = (IsOpenFn)GetProcAddress(m.hModule, "KHAOS_IsMenuOpen")) g_panels[n++] = fn;
    InterlockedExchange(&g_panelCount, n);
    CloseHandle(s);
}

// ------------------------------------------------------------ runs on the window thread
bool g_wasOpen = false;
int g_added = 0;
DWORD g_tickThread = 0;  // the thread that owns the cursor state: the window's thread, or the input polling thread until it is known
void Tick() {
    const bool open = HubOpen() || g_extra != 0;
    if (open) {
        for (int i = 0; i < 32; ++i) {
            CURSORINFO ci = {}; ci.cbSize = sizeof(ci);
            if (!GetCursorInfo(&ci) || (ci.flags & CURSOR_SHOWING)) break;
            ShowCursor(TRUE); ++g_added;
        }
        CURSORINFO ci = {}; ci.cbSize = sizeof(ci);
        if (GetCursorInfo(&ci) && !ci.hCursor) {  // counter says visible but nobody set a shape
            static HCURSOR arrow = LoadCursorA(nullptr, (LPCSTR)IDC_ARROW);
            SetCursor(arrow);
        }
    } else if (g_wasOpen) {
        while (g_added > 0) { ShowCursor(FALSE); --g_added; }
        if (g_restoreHidden) SetCursor(nullptr);
        CURSORINFO ci = {}; ci.cbSize = sizeof(ci);
        GetCursorInfo(&ci);
        w32::Log("CursorFix: hub closed, cursor restored (showing=%d, shape=%s)", (ci.flags & CURSOR_SHOWING) ? 1 : 0, ci.hCursor ? "set" : "none");
    }
    g_wasOpen = open;
}

LRESULT CALLBACK OurProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == kTickMsg) { g_tickThread = GetCurrentThreadId(); Tick(); return 0; }
    if (MouseCaptured() && ((m >= WM_MOUSEFIRST && m <= 0x020E && m != WM_MOUSEACTIVATE) || m == WM_NCMOUSEMOVE)) {
        // KHA OS (installed after us, so it runs first) has already seen this message: the game must not.
        return 0;
    }
    return g_unicode ? CallWindowProcW(g_prevProc, h, m, w, l) : CallWindowProcA(g_prevProc, h, m, w, l);
}

struct Search { HWND best = nullptr; int score = 0; bool log = false; };
BOOL CALLBACK FindGameWindow(HWND h, LPARAM lp) {
    auto* s = (Search*)lp;
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || GetWindow(h, GW_OWNER)) return TRUE;
    char cls[64] = {}; GetClassNameA(h, cls, sizeof(cls));
    RECT r = {}; GetClientRect(h, &r);
    if (s->log) w32::Log("CursorFix: window candidate class='%s' visible=%d client=%ldx%ld", cls, IsWindowVisible(h) ? 1 : 0, r.right, r.bottom);
    if (!strcmp(cls, "ConsoleWindowClass") || !strcmp(cls, "IME") || !strcmp(cls, "InputManagerLEDummy")) return TRUE;
    int score = 0;
    if (!strcmp(cls, "Skyrim")) score += 100;
    if (IsWindowVisible(h)) score += 10;
    if (r.right >= 320 && r.bottom >= 200) score += 5;
    if (score > s->score) { s->score = score; s->best = h; }
    return TRUE;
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

    HMODULE exe = GetModuleHandleA(nullptr);
    w32::Log("CursorFix: game imports GetCursorPos=%d SetCursorPos=%d",
             w32::IatHook(exe, "user32", "GetCursorPos", 0, (void*)HookGetCursorPos, (void**)&g_origGetPos) ? 1 : 0,
             w32::IatHook(exe, "user32", "SetCursorPos", 0, (void*)HookSetCursorPos, (void**)&g_origSetPos) ? 1 : 0);

    // outermost-but-one window procedure: installed now, so KHA OS (which subclasses when it opens) sits in front of it
    HWND win = nullptr;
    for (int i = 0; !win; ++i) {  // never give up: heavily modded games take minutes to show their window
        Search se; se.log = (i == 150);  // after 75 s, say what windows exist (once)
        EnumWindows(FindGameWindow, (LPARAM)&se);
        if (se.best && se.score >= 100) win = se.best;                 // the "Skyrim" window class
        else if (se.best && i > 40 && se.score >= 15) win = se.best;   // otherwise a visible, big enough window, after 20 s
        else Sleep(500);
    }
    if (win) {
        g_hwnd = win;
        g_unicode = IsWindowUnicode(win) != 0;
        g_prevProc = (WNDPROC)(g_unicode ? SetWindowLongPtrW(win, GWLP_WNDPROC, (LONG_PTR)OurProc)
                                         : SetWindowLongPtrA(win, GWLP_WNDPROC, (LONG_PTR)OurProc));
        w32::Log("CursorFix: game window %p subclassed (%s)", (void*)win, g_unicode ? "unicode" : "ansi");
    }
    Sleep(8000);  // let the other plugins load
    ScanPanels();
    // heartbeat: the cursor state has to be handled on the window's own thread
    while (g_hwnd) { PostMessageA(g_hwnd, kTickMsg, 0, 0); Sleep(16); }
    return 0;
}
}  // namespace

bool HubOpen() { uint8_t* k = g_khaos; return g_enabled && k && k[kRvaHubOpen]; }

bool HubOnlyCaptured() {
    if (!g_enabled) return false;
    if (HubOpen()) return true;
    if (g_pageProbe && g_pageProbe()) return true;
    for (LONG i = 0; i < g_panelCount; ++i) if (g_panels[i]()) return true;
    return false;
}

bool MouseCaptured() {
    if (g_extra) return true;
    if (!g_enabled) return false;
    if (HubOpen()) return true;
    if (g_pageProbe && g_pageProbe()) return true;
    for (LONG i = 0; i < g_panelCount; ++i) if (g_panels[i]()) return true;
    return false;
}

void TickFromInput() {
    const DWORD me = GetCurrentThreadId();
    if (!g_tickThread) g_tickThread = me;  // until the window's thread is known
    if (me == g_tickThread) Tick();
}

void SetEnabled(bool on) { g_enabled = on ? 1 : 0; }
void SetExtraCapture(bool on) { g_extra = on ? 1 : 0; }
void* GameWindow() { return (void*)g_hwnd; }
void SetRestoreHidden(bool on) { g_restoreHidden = on ? 1 : 0; }
void SetPageProbe(bool (*probe)()) { g_pageProbe = probe; }

void Start() {
    if (HANDLE t = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr)) CloseHandle(t);
}

}  // namespace cursorfix
