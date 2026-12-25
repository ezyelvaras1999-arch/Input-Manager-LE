// Input Manager LE - engine-independent core.
// Port of the combo / tap / hold state machine of Input Manager (KeyManager in Events.cpp).
// Copyright (C) 2026. GPL-3.0-or-later (derived from Input Manager, GPL-3.0).
#pragma once
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace imcore {

// Same numeric values as InputManagerAPI (0 ignored, 1 tap, 2 hold, 3 gesture, 4 press).
enum ActionState : int { kIgnored = 0, kTap = 1, kHold = 2, kGesture = 3, kPress = 4 };

// Unified key codes (same as the original): keyboard 0-255 (DIK), mouse 256+n,
// gamepad 266 + XInput button mask (triggers: 266+9 / 266+10).
constexpr uint32_t kMouseBase = 256;
constexpr uint32_t kGamepadBase = 266;

struct DeviceMapping {
    uint32_t mainKey = 0;
    int mainAction = 0;
    int mainTaps = 1;
    uint32_t modKey = 0;
    int modAction = 0;
    int modTaps = 1;
};

// What an action does by itself when it fires (besides telling the mods that listen to it).
enum EffectType : int {
    kEffectNone = 0,
    kEffectToggleTyping = 1,      // typing mode on / off: other mods' hotkeys stop seeing the keyboard
    kEffectTypingWhileHeld = 2,   // typing mode on while the input is held (Press / Hold actions)
    kEffectToggleMonitor = 3,     // on-screen key monitor on / off
    kEffectMessage = 4,           // message on the screen (text)
    kEffectSendKey = 5,           // send a keyboard key (with optional Shift / Ctrl / Alt) to the game
    kEffectToggleKeyboard = 6,    // open / close the virtual keyboard
};
enum SendMode : int { kSendFollow = 0, kSendPulse = 1 };  // follow: held while the input is held; pulse: a short press
enum SendMods : int { kModShift = 1, kModCtrl = 2, kModAlt = 4 };
struct ActionEffect {
    int type = kEffectNone;
    std::string text;
    int code = 0;      // kEffectSendKey: DirectInput scan code of the key to send
    int mods = 0;      // kEffectSendKey: SendMods bits
    int mode = kSendFollow;
    int ms = 80;       // kEffectSendKey, pulse length
    int delay = 0;     // kEffectSendKey, ms to wait before sending (several effects make a short macro)
};

struct Mapping {
    DeviceMapping pc;
    DeviceMapping pad;
    bool useCustomTimings = false;
    float holdDuration = 0.5f;
    float tapWindow = 0.35f;
    int gamepadGestureStick = 0;
    std::vector<ActionEffect> effects;
};

struct Listener {
    int actionID;
    std::string modName;
    std::string purpose;
    std::vector<int> validMain;
    std::vector<int> validMod;
};

enum class EventKind { Triggered, Released };
// tapBinding: the event comes from a tap (it has no release event afterwards).
using Sink = std::function<void(EventKind, int actionID, const std::string& name, bool tapBinding)>;

class Engine {
public:
    explicit Engine(float defaultHold = 0.5f, float defaultTapWindow = 0.35f);

    void SetDefaults(float hold, float tapWindow);  // global timings, used when an action has no custom ones

    // --- actions ---
    int CreateAction(const std::string& name);  // -1 if empty or already exists
    bool RenameAction(int id, const std::string& name);  // false if empty or taken by another action
    bool DeleteAction(int id);                  // refused while 2+ mods listen to it
    size_t ActionCount() const;
    std::string ActionName(int id) const;
    int FindAction(const std::string& name) const;
    bool GetMapping(int id, Mapping& out) const;
    bool SetMapping(int id, const Mapping& m);
    // Returns the id of another action that uses exactly the same PC (pad=false) or pad mapping, or -1.
    int FindConflict(int id, const Mapping& m, bool pad) const;

    // --- listeners ---
    void UpdateListener(int id, const std::string& mod, const std::string& purpose, bool registering,
                        const std::vector<int>& validMain, const std::vector<int>& validMod);
    size_t ListenerCount(int id) const;
    std::string ListenerMod(int id, size_t index) const;

    // --- runtime ---
    void SetSink(Sink s);
    void Feed(uint32_t key, bool down, double now);  // called from the input hooks
    void Tick(double now);                           // called once per frame
    void ResetInputs();

    // Set when actions or mappings change (the host saves them).
    bool TakeDirty();

private:
    struct KeyState {
        bool down = false, heldFired = false, pressFired = false, usedAsModifier = false;
        double lastDown = -1e9, lastUp = -1e9;
    };
    struct Binding {
        int actionId;
        bool pad;
        uint32_t mainKey, modKey;
        int mainState, modState, mainTaps, modTaps;
        float hold, tapWindow;
        bool activeHold = false;
        // tap bookkeeping
        uint32_t tapKey = 0, anchorKey = 0;
        int tapState = 0, anchorState = 0, requiredTaps = 0;
        int taps = 0;
        double lastTapUp = -1e9;
        bool pending = false;
        double fireAt = 0;
        bool isTap() const { return requiredTaps > 0; }
    };
    struct Action {
        std::string name;
        Mapping map;
    };
    struct Pending { EventKind kind; int id; std::string name; bool tap = false; };

    void Rebuild();
    bool Cond(uint32_t key, int state, double now, float hold, bool asModifier);
    void EvalNonTap(uint32_t keyId, double now, std::vector<Pending>& out);
    void EvalHolds(double now, std::vector<Pending>& out);
    void Fire(Binding& b, double now, std::vector<Pending>& out);
    void OnTapRelease(uint32_t key, double pressDur, bool wasUsed, double now, std::vector<Pending>& out);
    void ResetTapGroup(const Binding& fired);
    void Flush(std::vector<Pending>& out);
    float HoldOf(const Mapping& m) const { return m.useCustomTimings ? m.holdDuration : defHold_; }
    float WinOf(const Mapping& m) const { return m.useCustomTimings ? m.tapWindow : defWin_; }

    mutable std::mutex mu_;
    float defHold_, defWin_;
    std::vector<Action> actions_;
    std::vector<Binding> bindings_;
    std::vector<Listener> listeners_;
    std::unordered_map<uint32_t, KeyState> keys_;
    Sink sink_;
    bool dirty_ = false;
};

}  // namespace imcore
