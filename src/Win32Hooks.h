// Small Win32 hooking helpers shared by the two plugins: logging, XInput, DirectInput.
// No SKSE SDK needed: a LE (x86) SKSE plugin only has to export SKSEPlugin_Query / SKSEPlugin_Load.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX  // windows.h min/max macros break std::min / std::max under MSVC
#endif
#define WIN32_LEAN_AND_MEAN
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <windows.h>
#include <dinput.h>
#include <xinput.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <string>

namespace w32 {

// ------------------------------------------------------------------ log
inline std::string& LogPath() { static std::string p; return p; }
inline void Log(const char* fmt, ...) {
    if (LogPath().empty()) return;
    char msg[512];
    va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof(msg), fmt, ap); va_end(ap);
    if (FILE* f = fopen(LogPath().c_str(), "a")) { fprintf(f, "[%8lu] %s\n", (unsigned long)GetTickCount(), msg); fclose(f); }
}
inline std::string ModuleDir(HMODULE self) {
    char p[MAX_PATH]; DWORD n = GetModuleFileNameA(self, p, MAX_PATH);
    std::string s(p, n);
    size_t k = s.find_last_of("\\/");
    return k == std::string::npos ? std::string(".") : s.substr(0, k);
}
inline double Now() {
    static LARGE_INTEGER f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x; }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}

// ------------------------------------------------------------ memory patch
inline bool Patch(void* dst, const void* src, size_t n) {
    DWORD old;
    if (!VirtualProtect(dst, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy(dst, src, n);
    VirtualProtect(dst, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), dst, n);
    return true;
}

// ------------------------------------------------------------------ IAT
// Replaces an imported function in `module`'s import table. `dllPrefix` (case-insensitive, may be empty)
// restricts the match to one DLL. `ordinal` (0 = none) also matches imports by ordinal.
inline bool IatHook(HMODULE module, const char* dllPrefix, const char* func, WORD ordinal, void* hook, void** original) {
    auto base = (uint8_t*)module;
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); d->Name; ++d) {
        const char* dll = (const char*)(base + d->Name);
        if (dllPrefix && dllPrefix[0] && _strnicmp(dll, dllPrefix, strlen(dllPrefix)) != 0) continue;
        auto names = (IMAGE_THUNK_DATA*)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        auto slots = (IMAGE_THUNK_DATA*)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            bool match = false;
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) match = ordinal && IMAGE_ORDINAL(names->u1.Ordinal) == ordinal;
            else match = strcmp((const char*)((IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData))->Name, func) == 0;
            if (!match) continue;
            *original = (void*)slots->u1.Function;
            return Patch((void*)&slots->u1.Function, &hook, sizeof(void*));
        }
    }
    return false;
}

// ------------------------------------------------------------------ XInput
using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

// Hot-patch hook (MS system DLLs start with "mov edi,edi" and have 5 free bytes before the function).
// If another plugin already hot-patched the function, ours is chained in front of it.
inline bool HookXInputFunction(uint8_t* fn, void* hook, void** original) {
    uint8_t* pre = fn - 5;
    if (fn[0] == 0x8B && fn[1] == 0xFF) {
        bool padding = true;
        for (int i = 0; i < 5; ++i) if (pre[i] != 0x90 && pre[i] != 0xCC) padding = false;
        if (!padding) return false;
        *original = fn + 2;
        uint8_t jmp[5] = {0xE9}; *(int32_t*)(jmp + 1) = (int32_t)((uint8_t*)hook - (pre + 5));
        uint8_t shortJmp[2] = {0xEB, 0xF9};
        return Patch(pre, jmp, 5) && Patch(fn, shortJmp, 2);
    }
    if (fn[0] == 0xEB && fn[1] == 0xF9 && pre[0] == 0xE9) {  // already hot-patched: chain
        *original = pre + 5 + *(int32_t*)(pre + 1);
        uint8_t jmp[5] = {0xE9}; *(int32_t*)(jmp + 1) = (int32_t)((uint8_t*)hook - (pre + 5));
        return Patch(pre, jmp, 5);
    }
    return false;
}

// Hooks XInputGetState: first in the game's import table (works whatever the DLL prologue is),
// then by hot-patching the DLL function as a fallback.
inline bool InstallXInputHook(XInputGetStateFn hook, XInputGetStateFn* original, int waitMs = 60000) {
    {
        void* orig = nullptr;
        if (IatHook(GetModuleHandleA(nullptr), "xinput", "XInputGetState", 2, (void*)hook, &orig)) {
            *original = (XInputGetStateFn)orig;
            Log("XInput: hooked in the game's import table");
            return true;
        }
        Log("XInput: not found in the game's import table, trying the DLL");
    }
    static const char* names[] = {"xinput1_3.dll", "xinput1_4.dll", "xinput9_1_0.dll", "xinput1_2.dll", "xinput1_1.dll"};
    for (int waited = 0; waited <= waitMs; waited += 250) {
        for (const char* n : names) {
            HMODULE m = GetModuleHandleA(n);
            if (!m) continue;
            auto fn = (uint8_t*)GetProcAddress(m, "XInputGetState");
            if (!fn) continue;
            void* orig = nullptr;
            if (HookXInputFunction(fn, (void*)hook, &orig)) { *original = (XInputGetStateFn)orig; Log("XInput: hook installed on %s", n); return true; }
            Log("XInput: %s found but its prologue is not hot-patchable (%02X %02X)", n, fn[0], fn[1]);
            return false;
        }
        Sleep(250);
    }
    Log("XInput: no xinput DLL loaded after %d ms (no gamepad support)", waitMs);
    return false;
}

// -------------------------------------------------------------- DirectInput
// Patches IDirectInputDevice8 vtables (A and W) so GetDeviceState / GetDeviceData can be observed.
enum class DevKind { Unknown, Keyboard, Mouse, Other };
struct DiCallbacks {
    // Called after the original call. For State: data = buffer (size = cbData). For Data: entries.
    void (*onKeyboardState)(const uint8_t* keys256) = nullptr;
    void (*onMouseState)(const uint8_t* state, DWORD size) = nullptr;
    void (*onData)(DevKind kind, const DIDEVICEOBJECTDATA* d, DWORD n) = nullptr;
    // Keys sent to the game: added to the keyboard's state / buffered data after the readers above have run.
    void (*injectKeyboardState)(uint8_t* keys256) = nullptr;
    DWORD (*injectKeyboardData)(DIDEVICEOBJECTDATA* d, DWORD n, DWORD capacity) = nullptr;
    // Return true to hide the mouse from the game right now.
    bool (*blockMouse)() = nullptr;
    // Hide keys from the game (the observers above still see the real state).
    void (*filterKeyboardState)(uint8_t* keys256) = nullptr;
    DWORD (*filterKeyboardData)(DIDEVICEOBJECTDATA* d, DWORD n) = nullptr;  // returns the new count
    void (*onFrame)() = nullptr;  // every call, on the thread that reads input
};

DevKind ClassifyDevice(void* dev);
bool InstallDirectInputHooks(const DiCallbacks& cb);

}  // namespace w32
