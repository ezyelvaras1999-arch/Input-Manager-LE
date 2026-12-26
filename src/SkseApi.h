// The part of the SKSE 1.7.3 plugin interface this plugin needs (no SDK).
#pragma once
#include <cstdint>
namespace skse {
struct PluginInfo { uint32_t infoVersion; const char* name; uint32_t version; };
struct Interface {
    uint32_t skseVersion, runtimeVersion, editorVersion, isEditor;
    void* (*QueryInterface)(uint32_t id);
    uint32_t (*GetPluginHandle)();
    uint32_t (*GetReleaseIndex)();
};
constexpr uint32_t kInterface_Messaging = 5;
struct MessagingInterface {
    struct Message { const char* sender; uint32_t type; uint32_t dataLen; void* data; };
    using EventCallback = void (*)(Message*);
    uint32_t interfaceVersion;
    bool (*RegisterListener)(uint32_t listener, const char* sender, EventCallback handler);
    bool (*Dispatch)(uint32_t sender, uint32_t messageType, void* data, uint32_t dataLen, const char* receiver);
    void* (*GetEventDispatcher)(uint32_t dispatcherId);
};
constexpr uint32_t kDispatcher_ModEvent = 0;
}
