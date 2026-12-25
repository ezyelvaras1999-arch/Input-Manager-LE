// Skyrim LE 1.9.32.0.8 (SKSE 1.7.3 headers): g_inputEventDispatcher = *(InputEventDispatcher**)0x01B2E724.
// EventDispatcher layout: SimpleLock (8) + tArray<Sink*> eventSinks { entries, capacity, count } at +0x08.
// BSTEventSink<InputEvent>: vtable[0] = destructor, vtable[1] = ReceiveEvent(InputEvent** evn, dispatcher).
// InputEvent: vtbl +0, deviceType +4 (0 kbd, 1 mouse, 2 pad), eventType +8 (0 button, 2 char, 3 thumbstick), next +0xC.
// ButtonEvent / ThumbstickEvent: keyMask at +0x14 (keyboard = scan code, pad = XInput mask, left stick = 0xB).
#include "InputGate.h"
#include "Win32Hooks.h"
#include <cctype>

#ifdef _MSC_VER
#define GATE_FASTCALL __fastcall
#else
#define GATE_FASTCALL __attribute__((fastcall))
#endif

namespace inputgate {
namespace {
constexpr uintptr_t kDispatcherPtr = 0x01B2E724;
using ReceiveFn = uint32_t(GATE_FASTCALL*)(void* self, void* edx, void** evn, void* dispatcher);

struct Entry { void** vtbl; ReceiveFn orig; bool third; };
Entry g_entries[48];
volatile LONG g_nEntries = 0, g_nGame = 0, g_nThird = 0;
volatile LONG g_blocked = 0, g_typing = 0, g_vk = 0;
Config g_cfg;
uint8_t* g_exeBase = nullptr;
size_t g_exeSize = 0;
HMODULE g_self = nullptr;

bool IsGameAddress(const void* p) {
    auto a = (const uint8_t*)p;
    return a >= g_exeBase && a < g_exeBase + g_exeSize;
}

bool BlockForGame(const uint8_t* e, bool keysOn, bool vk) {
    const uint32_t dev = *(const uint32_t*)(e + 4), type = *(const uint32_t*)(e + 8);
    if (dev == 1) return g_cfg.blockMouse;  // mouse: movement, buttons, wheel
    if (dev == 2 && vk) return true;        // virtual keyboard open: every gamepad event is for it
    if (type == 0) {                        // button
        const uint32_t key = *(const uint32_t*)(e + 0x14);
        if (dev == 0) return keysOn && key < 256 && g_cfg.blockKey && g_cfg.blockKey[key];
        if (dev == 2) {
            if (g_cfg.blockPadNav && (key == 1 || key == 2 || key == 4 || key == 8)) return true;
            if (g_cfg.blockPadConfirm && key == 0x1000) return true;
        }
    } else if (type == 3 && dev == 2) {     // thumbstick
        if (g_cfg.blockPadNav && *(const uint32_t*)(e + 0x14) == 0xB) return true;
    }
    return false;
}

// Typing mode: other receivers do not see keyboard buttons (character events still pass).
bool BlockForOthers(const uint8_t* e) {
    return *(const uint32_t*)(e + 4) == 0 && *(const uint32_t*)(e + 8) == 0;
}

Entry* FindEntry(void* self) {
    void** v = *(void***)self;
    for (LONG i = 0; i < g_nEntries; ++i) if (g_entries[i].vtbl == v) return &g_entries[i];
    return nullptr;
}

template <class Pred>
uint32_t Filtered(Entry* en, void* self, void* edx, void** evn, void* dispatcher, Pred block) {
    uint8_t* node[64]; void* next[64]; bool keep[64];
    int n = 0, kept = 0;
    for (uint8_t* e = (uint8_t*)*evn; e && n < 64; e = *(uint8_t**)(e + 0xC)) { node[n] = e; next[n] = *(void**)(e + 0xC); ++n; }
    if (n == 64 && next[63]) return en->orig(self, edx, evn, dispatcher);  // unexpectedly long list: do not touch
    for (int i = 0; i < n; ++i) { keep[i] = !block(node[i]); kept += keep[i]; }
    if (kept == n) return en->orig(self, edx, evn, dispatcher);

    InterlockedExchangeAdd(&g_blocked, n - kept);
    void* head = nullptr; int last = -1;
    for (int i = 0; i < n; ++i) {
        if (!keep[i]) continue;
        if (last < 0) head = node[i]; else *(void**)(node[last] + 0xC) = node[i];
        last = i;
    }
    if (last >= 0) *(void**)(node[last] + 0xC) = nullptr;
    uint32_t r = 0;
    if (head) { void* h = head; r = en->orig(self, edx, &h, dispatcher); }
    for (int i = 0; i < n; ++i) *(void**)(node[i] + 0xC) = next[i];  // the other receivers see the untouched list
    return r;
}

uint32_t GATE_FASTCALL Hook(void* self, void* edx, void** evn, void* dispatcher) {
    Entry* en = FindEntry(self);
    if (!en) return 0;
    if (!evn || !*evn) return en->orig(self, edx, evn, dispatcher);
    if (en->third) {
        if (!g_typing) return en->orig(self, edx, evn, dispatcher);
        return Filtered(en, self, edx, evn, dispatcher, BlockForOthers);
    }
    const bool vk = g_vk != 0;
    if (!vk && (!g_cfg.captured || !g_cfg.captured())) return en->orig(self, edx, evn, dispatcher);
    const bool keysOn = g_cfg.keysCaptured ? g_cfg.keysCaptured() : (g_cfg.captured && g_cfg.captured());
    return Filtered(en, self, edx, evn, dispatcher, [keysOn, vk](const uint8_t* e) { return BlockForGame(e, keysOn, vk); });
}

bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return (const uint8_t*)p + n <= (const uint8_t*)mbi.BaseAddress + mbi.RegionSize;
}

// Returns the module that owns `code`, or null. `name` receives its file name in lower case.
HMODULE OwnerModule(const void* code, char* name, size_t cap) {
    HMODULE m = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)code, &m) || !m) return nullptr;
    char path[MAX_PATH] = {};
    GetModuleFileNameA(m, path, MAX_PATH);
    const char* base = strrchr(path, '\\');
    base = base ? base + 1 : path;
    size_t i = 0;
    for (; base[i] && i + 1 < cap; ++i) name[i] = (char)std::tolower((unsigned char)base[i]);
    name[i] = 0;
    return m;
}

void Scan() {
    void** pp = (void**)kDispatcherPtr;
    if (!Readable(pp, 4)) return;
    uint8_t* d = (uint8_t*)*pp;
    if (!d || !Readable(d, 0x30)) return;
    void** entries = *(void***)(d + 0x08);
    uint32_t count = *(uint32_t*)(d + 0x10);
    if (!entries || count == 0 || count > 64 || !Readable(entries, count * 4)) return;
    for (uint32_t i = 0; i < count; ++i) {
        void* sink = entries[i];
        if (!sink || !Readable(sink, 4)) continue;
        void** vt = *(void***)sink;
        if (!vt || !Readable(vt, 8)) continue;
        bool known = false;
        for (LONG k = 0; k < g_nEntries; ++k) if (g_entries[k].vtbl == vt) known = true;
        if (known || g_nEntries >= 48) continue;

        bool third = false;
        char mod[64] = "";
        if (IsGameAddress(vt)) {
            if (!IsGameAddress(vt[1])) continue;
        } else {
            HMODULE owner = OwnerModule(vt[1], mod, sizeof(mod));
            if (!owner || owner == g_self || strcmp(mod, "khaos.dll") == 0) continue;  // never filter KHA OS or ourselves
            third = true;
        }
        g_entries[g_nEntries] = {vt, (ReceiveFn)vt[1], third};
        void* hook = (void*)Hook;
        if (w32::Patch(&vt[1], &hook, sizeof(void*))) {
            InterlockedIncrement(&g_nEntries);
            if (third) { InterlockedIncrement(&g_nThird); w32::Log("InputGate: receiver of %s patched (typing mode only)", mod); }
            else { InterlockedIncrement(&g_nGame); w32::Log("InputGate: game input receiver patched (vtable %p)", (void*)vt); }
        }
    }
}

DWORD WINAPI Worker(void*) {
    for (;;) { Scan(); Sleep(1000); }  // receivers are registered over time (menus, controls, other plugins)
}
}  // namespace

void Start(const Config& cfg) {
    g_cfg = cfg;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&Start, &g_self);
    auto base = (uint8_t*)GetModuleHandleA(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    g_exeBase = base; g_exeSize = nt->OptionalHeader.SizeOfImage;
    if (HANDLE t = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr)) CloseHandle(t);
}
void Update(const Config& cfg) { g_cfg = cfg; }
void SetTyping(bool on) { g_typing = on ? 1 : 0; }
void SetVirtualKeyboard(bool on) { g_vk = on ? 1 : 0; }
bool Typing() { return g_typing != 0; }
long BlockedEvents() { return g_blocked; }
long PatchedSinks() { return g_nGame; }
long PatchedThirdParty() { return g_nThird; }
}  // namespace inputgate
