// SKSE 1.7.3 headers for Skyrim 1.9.32: StringCache::Ref ctor 0x00A511C0, Release 0x00A511B0 (the BSFixedString inside the event),
// EventDispatcher::SendEvent_Internal 0x006EBC10 (this = the dispatcher, one argument: the event).
// SKSEModCallbackEvent = { BSFixedString eventName; BSFixedString strArg; float numArg; TESForm* sender; }.
#include "PapyrusEvents.h"
#include "MenuWatch.h"
#include "Win32Hooks.h"

#ifdef _MSC_VER
#define PE_FASTCALL __fastcall
#else
#define PE_FASTCALL __attribute__((fastcall))
#endif

namespace papyrus {
namespace {
struct StrRef { const char* data; };
struct ModEvent { StrRef name; StrRef str; float num; void* sender; };
using CtorFn = void*(PE_FASTCALL*)(StrRef* self, void* edx, const char* buf);
using ReleaseFn = void(PE_FASTCALL*)(StrRef* self, void* edx);
using SendFn = void(PE_FASTCALL*)(void* dispatcher, void* edx, void* evn);
const CtorFn kCtor = (CtorFn)0x00A511C0;
const ReleaseFn kRelease = (ReleaseFn)0x00A511B0;
const SendFn kSend = (SendFn)0x006EBC10;

const skse::MessagingInterface* g_msg = nullptr;
void* g_dispatcher = nullptr;
bool g_ready = false, g_warned = false;
long g_sent = 0;

// The papyrus VM is up once the game has any menu (main menu, HUD); sending earlier could be lost or unsafe.
bool Ready() {
    if (g_ready) return true;
    if (!menuwatch::AnyMenuOpen()) return false;
    g_ready = true;
    return true;
}
}  // namespace

void Init(const skse::Interface* s) {
    if (!s || !s->QueryInterface) { w32::Log("Papyrus events: the SKSE interface is not available"); return; }
    g_msg = (const skse::MessagingInterface*)s->QueryInterface(skse::kInterface_Messaging);
    if (!g_msg || g_msg->interfaceVersion < 1 || !g_msg->GetEventDispatcher) { g_msg = nullptr; w32::Log("Papyrus events: SKSE does not offer its event dispatcher"); return; }
    w32::Log("Papyrus events: SKSE messaging interface found");
}

void SendActionEvent(bool released, int id, const char* name) {
    if (!g_msg || !Ready()) return;
    if (!g_dispatcher) {
        g_dispatcher = g_msg->GetEventDispatcher(skse::kDispatcher_ModEvent);
        if (!g_dispatcher) { if (!g_warned) { g_warned = true; w32::Log("Papyrus events: no mod event dispatcher"); } return; }
        w32::Log("Papyrus events: mod event dispatcher %p", g_dispatcher);
    }
    ModEvent ev = {};
    ev.name.data = nullptr; ev.str.data = nullptr; ev.num = (float)id; ev.sender = nullptr;
    kCtor(&ev.name, nullptr, released ? "InputManager_ActionReleased" : "InputManager_ActionTriggered");
    kCtor(&ev.str, nullptr, name ? name : "");
    kSend(g_dispatcher, nullptr, &ev);
    kRelease(&ev.name, nullptr);
    kRelease(&ev.str, nullptr);
    if (++g_sent == 1) w32::Log("Papyrus events: first event sent (%s, id %d)", name ? name : "", id);
}

long Sent() { return g_sent; }
}  // namespace papyrus
