#include "Win32Hooks.h"

namespace w32 {

namespace {
using StateFn = HRESULT(WINAPI*)(void*, DWORD, void*);
using DataFn = HRESULT(WINAPI*)(void*, DWORD, DIDEVICEOBJECTDATA*, DWORD*, DWORD);
struct VT { void** vtbl; StateFn state; DataFn data; };
VT g_vt[8];
int g_nvt = 0;
DiCallbacks g_cb;

struct Cached { void* dev; DevKind kind; };
Cached g_cache[32];
volatile LONG g_cacheN = 0;

const VT* FindVT(void* dev) {
    void** v = *(void***)dev;
    for (int i = 0; i < g_nvt; ++i) if (g_vt[i].vtbl == v) return &g_vt[i];
    return &g_vt[0];
}

HRESULT WINAPI HookState(void* dev, DWORD size, void* out) {
    HRESULT hr = FindVT(dev)->state(dev, size, out);
    if (g_cb.onFrame) g_cb.onFrame();
    if (SUCCEEDED(hr) && out) {
        DevKind k = ClassifyDevice(dev);
        if (k == DevKind::Keyboard && size == 256) {
            if (g_cb.onKeyboardState) g_cb.onKeyboardState((const uint8_t*)out);
            if (g_cb.injectKeyboardState) g_cb.injectKeyboardState((uint8_t*)out);
            if (g_cb.filterKeyboardState) g_cb.filterKeyboardState((uint8_t*)out);
        } else if (k == DevKind::Mouse) {
            if (g_cb.onMouseState) g_cb.onMouseState((const uint8_t*)out, size);
            if (g_cb.blockMouse && g_cb.blockMouse()) memset(out, 0, size);
        }
    }
    return hr;
}

HRESULT WINAPI HookData(void* dev, DWORD objSize, DIDEVICEOBJECTDATA* out, DWORD* count, DWORD flags) {
    const DWORD capacity = count ? *count : 0;  // in: room for this many events
    HRESULT hr = FindVT(dev)->data(dev, objSize, out, count, flags);
    if (g_cb.onFrame) g_cb.onFrame();
    if (SUCCEEDED(hr) && count) {
        DevKind k = ClassifyDevice(dev);
        if (out && !(flags & DIGDD_PEEK) && objSize == sizeof(DIDEVICEOBJECTDATA) && *count != 0xFFFFFFFF && g_cb.onData)
            g_cb.onData(k, out, *count);
        if (k == DevKind::Keyboard && out && !(flags & DIGDD_PEEK) && objSize == sizeof(DIDEVICEOBJECTDATA) &&
            *count != 0xFFFFFFFF && g_cb.filterKeyboardData)
            *count = g_cb.filterKeyboardData(out, *count);
        if (k == DevKind::Keyboard && out && !(flags & DIGDD_PEEK) && objSize == sizeof(DIDEVICEOBJECTDATA) &&
            capacity != 0xFFFFFFFF && g_cb.injectKeyboardData)
            *count = g_cb.injectKeyboardData(out, *count, capacity);
        if (k == DevKind::Mouse && g_cb.blockMouse && g_cb.blockMouse()) *count = 0;
    }
    return hr;
}

bool PatchSlot(void** slot, void* value) { return Patch(slot, &value, sizeof(void*)); }
}  // namespace

DevKind ClassifyDevice(void* dev) {
    LONG n = g_cacheN;
    for (LONG i = 0; i < n && i < 32; ++i) if (g_cache[i].dev == dev) return g_cache[i].kind;
    using CapsFn = HRESULT(WINAPI*)(void*, DIDEVCAPS*);
    DIDEVCAPS c = {}; c.dwSize = sizeof(c);
    DevKind k = DevKind::Other;
    if (SUCCEEDED(((CapsFn)(*(void***)dev)[3])(dev, &c))) {
        BYTE t = (BYTE)(c.dwDevType & 0xFF);
        if (t == DI8DEVTYPE_MOUSE) k = DevKind::Mouse;
        else if (t == DI8DEVTYPE_KEYBOARD) k = DevKind::Keyboard;
    } else {
        return DevKind::Unknown;  // do not cache a failed query
    }
    LONG idx = InterlockedIncrement(&g_cacheN) - 1;
    if (idx < 32) { g_cache[idx].dev = dev; g_cache[idx].kind = k; }
    return k;
}

bool InstallDirectInputHooks(const DiCallbacks& cb) {
    g_cb = cb;
    using CreateFn = HRESULT(WINAPI*)(HINSTANCE, DWORD, const IID&, void**, void*);
    HMODULE dll = LoadLibraryA("dinput8.dll");
    auto create = dll ? (CreateFn)GetProcAddress(dll, "DirectInput8Create") : nullptr;
    if (!create) { Log("DirectInput: dinput8.dll unavailable"); return false; }
    static const GUID iids[2] = {
        {0xBF798030, 0x483A, 0x4DA2, {0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00}},   // A
        {0xBF798031, 0x483A, 0x4DA2, {0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00}}};  // W
    static const GUID sysMouse = {0x6F1D2B60, 0xD5A0, 0x11CF, {0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
    static const GUID sysKeyboard = {0x6F1D2B61, 0xD5A0, 0x11CF, {0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
    const GUID* devs[2] = {&sysMouse, &sysKeyboard};
    using DevFn = HRESULT(WINAPI*)(void*, const GUID&, void**, void*);
    using RelFn = ULONG(WINAPI*)(void*);
    for (int i = 0; i < 2; ++i) {
        void* di = nullptr;
        if (FAILED(create(GetModuleHandleA(nullptr), 0x0800, iids[i], &di, nullptr)) || !di) continue;
        for (const GUID* g : devs) {
            void* dev = nullptr;
            if (FAILED(((DevFn)(*(void***)di)[3])(di, *g, &dev, nullptr)) || !dev) continue;
            void** v = *(void***)dev;
            bool known = false;
            for (int k = 0; k < g_nvt; ++k) if (g_vt[k].vtbl == v) known = true;
            if (!known && g_nvt < 8) {
                g_vt[g_nvt] = {v, (StateFn)v[9], (DataFn)v[10]};
                ++g_nvt;
                PatchSlot(&v[9], (void*)HookState);
                PatchSlot(&v[10], (void*)HookData);
            }
            ((RelFn)(*(void***)dev)[2])(dev);
        }
        ((RelFn)(*(void***)di)[2])(di);
    }
    Log(g_nvt ? "DirectInput: %d device vtable(s) hooked" : "DirectInput: nothing hooked", g_nvt);
    return g_nvt > 0;
}

}  // namespace w32
