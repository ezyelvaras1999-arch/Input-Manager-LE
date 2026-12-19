// Public API of Input Manager (LE port). The interface layout is the same as the original
// InputManagerAPI.h (V1 frozen, V2 adds the update result), without any SKSE/CommonLib type.
// Both DLLs must be built with the same compiler (C++ vtables), which the repository does.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX  // windows.h min/max macros break std::min / std::max under MSVC
#endif
#include <cstddef>
#include <cstdint>
#include <windows.h>

namespace InputManagerAPI {

constexpr uint32_t kAPIVersion1 = 1;
constexpr uint32_t kAPIVersion2 = 2;

struct ActionInfo {
    int id;
    const char* name;
    uint32_t pcMainKey;
    int pcMainAction;
    int pcMainTapCount;
    uint32_t pcModifierKey;
    int pcModAction;
    int pcModTapCount;
    uint32_t gamepadMainKey;
    int gamepadMainAction;
    int gamepadMainTapCount;
    uint32_t gamepadModifierKey;
    int gamepadModAction;
    int gamepadModTapCount;
    int gamepadGestureStick;
    bool useCustomTimings;
    float holdDuration;
    float tapWindow;
    bool isValid;
};

struct MotionInfo {
    int id;
    const char* name;
    float timeWindow;
    uint32_t pcSequence[20];
    int pcSequenceLength;
    uint32_t padSequence[20];
    int padSequenceLength;
    bool isValid;
};

enum class ActionUpdateCode : uint32_t {
    kSuccess = 0, kInvalidActionID, kInvalidMapping, kInvalidPCGesture, kInvalidGamepadGesture,
    kNameConflict, kPCMappingConflict, kGamepadMappingConflict, kPersistenceFailure, kInternalError
};

struct ActionUpdateResultV2 {
    uint32_t structSize = sizeof(ActionUpdateResultV2);
    uint32_t success = 0;
    ActionUpdateCode code = ActionUpdateCode::kInternalError;
    int32_t requestedActionID = -1;
    int32_t conflictingActionID = -1;
    char message[192]{};
};
static_assert(sizeof(ActionUpdateResultV2) == 212, "ABI of ActionUpdateResultV2");

class IInputManager {
public:
    virtual ~IInputManager() = default;
    virtual size_t GetInputCount(int inputType) = 0;
    virtual const char* GetInputName(int inputType, int inputID) = 0;
    virtual int CreateInput(int inputType, const char* inputName) = 0;
    virtual bool DeleteInput(int inputType, int inputID) = 0;
    virtual void UpdateListener(int inputType, int inputID, const char* modName, const char* purpose, bool isRegistering,
                                const int* validMainActions = nullptr, int mainCount = 0,
                                const int* validModActions = nullptr, int modCount = 0) = 0;
    virtual size_t GetListenerCount(int inputType, int inputID) = 0;
    virtual const char* GetListenerModName(int inputType, int inputID, size_t index) = 0;
    virtual ActionInfo GetActionInfo(int actionID) = 0;
    virtual bool UpdateActionMapping(int actionID, const ActionInfo& newMapping) = 0;
    virtual MotionInfo GetMotionInfo(int motionID) = 0;
    virtual bool UpdateMotionMapping(int motionID, const MotionInfo& newMapping) = 0;
};

class IInputManagerV2 : public IInputManager {
public:
    virtual uint32_t GetAPIVersion() const = 0;
    virtual ActionUpdateResultV2 UpdateActionMappingV2(int actionID, const ActionInfo& newMapping) = 0;
};

inline IInputManager* _API = nullptr;
inline IInputManagerV2* _APIV2 = nullptr;

inline IInputManager* RequestAPIDirect() {
    if (HMODULE h = GetModuleHandleW(L"InputManager.dll"))
        if (auto fn = (void* (*)())GetProcAddress(h, "GetInputManagerAPI")) _API = static_cast<IInputManager*>(fn());
    return _API;
}
inline IInputManagerV2* RequestAPIDirectV2() {
    if (HMODULE h = GetModuleHandleW(L"InputManager.dll"))
        if (auto fn = (void* (*)(uint32_t))GetProcAddress(h, "GetInputManagerAPIEx")) {
            _APIV2 = static_cast<IInputManagerV2*>(fn(kAPIVersion2));
            if (_APIV2) _API = _APIV2;
        }
    return _APIV2;
}

// LE extension: in-process listeners. kind: 0 = triggered, 1 = released.
// The original sends SKSE ModEvents; this DLL-to-DLL callback is the equivalent for native plugins.
using EventCallback = void (*)(int kind, int actionID, const char* actionName);
inline bool RegisterEventCallback(EventCallback cb) {
    if (HMODULE h = GetModuleHandleW(L"InputManager.dll"))
        if (auto fn = (bool (*)(EventCallback))GetProcAddress(h, "InputManager_RegisterEventCallback")) return fn(cb);
    return false;
}

}  // namespace InputManagerAPI
