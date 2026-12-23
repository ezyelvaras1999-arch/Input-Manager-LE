// Input Manager LE - engine-independent core. See ImCore.h.
#include "ImCore.h"
#include <algorithm>

namespace imcore {

Engine::Engine(float h, float w) : defHold_(h), defWin_(w) {}

void Engine::SetDefaults(float h, float w) {
    std::lock_guard<std::mutex> l(mu_);
    defHold_ = h; defWin_ = w;
    Rebuild();
}

// ---------------------------------------------------------------- actions
int Engine::CreateAction(const std::string& name) {
    std::lock_guard<std::mutex> l(mu_);
    if (name.empty()) return -1;
    for (auto& a : actions_)
        if (a.name == name) return -1;
    actions_.push_back({name, Mapping{}});
    dirty_ = true;
    Rebuild();
    return static_cast<int>(actions_.size()) - 1;
}

bool Engine::RenameAction(int id, const std::string& name) {
    std::lock_guard<std::mutex> l(mu_);
    if (name.empty() || id < 0 || id >= (int)actions_.size()) return false;
    for (size_t i = 0; i < actions_.size(); ++i)
        if ((int)i != id && actions_[i].name == name) return false;
    if (actions_[id].name != name) { actions_[id].name = name; dirty_ = true; }
    return true;
}

bool Engine::DeleteAction(int id) {
    std::lock_guard<std::mutex> l(mu_);
    if (id < 0 || id >= (int)actions_.size()) return false;
    std::vector<std::string> mods;
    for (auto& li : listeners_)
        if (li.actionID == id && std::find(mods.begin(), mods.end(), li.modName) == mods.end()) mods.push_back(li.modName);
    if (mods.size() > 1) return false;  // same rule as the original
    actions_.erase(actions_.begin() + id);
    // keep listener ids consistent with the shifted indices
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(), [&](const Listener& x) { return x.actionID == id; }),
                     listeners_.end());
    for (auto& li : listeners_)
        if (li.actionID > id) --li.actionID;
    dirty_ = true;
    Rebuild();
    return true;
}

size_t Engine::ActionCount() const { std::lock_guard<std::mutex> l(mu_); return actions_.size(); }

std::string Engine::ActionName(int id) const {
    std::lock_guard<std::mutex> l(mu_);
    return (id >= 0 && id < (int)actions_.size()) ? actions_[id].name : std::string();
}

int Engine::FindAction(const std::string& name) const {
    std::lock_guard<std::mutex> l(mu_);
    for (size_t i = 0; i < actions_.size(); ++i)
        if (actions_[i].name == name) return (int)i;
    return -1;
}

bool Engine::GetMapping(int id, Mapping& out) const {
    std::lock_guard<std::mutex> l(mu_);
    if (id < 0 || id >= (int)actions_.size()) return false;
    out = actions_[id].map;
    return true;
}

bool Engine::SetMapping(int id, const Mapping& m) {
    std::lock_guard<std::mutex> l(mu_);
    if (id < 0 || id >= (int)actions_.size()) return false;
    actions_[id].map = m;
    dirty_ = true;
    Rebuild();
    return true;
}

static bool SameDev(const DeviceMapping& a, const DeviceMapping& b) {
    return a.mainKey == b.mainKey && a.mainAction == b.mainAction && a.mainTaps == b.mainTaps &&
           a.modKey == b.modKey && a.modAction == b.modAction && a.modTaps == b.modTaps;
}

int Engine::FindConflict(int id, const Mapping& m, bool pad) const {
    std::lock_guard<std::mutex> l(mu_);
    const DeviceMapping& d = pad ? m.pad : m.pc;
    if (d.mainKey == 0) return -1;
    for (size_t i = 0; i < actions_.size(); ++i) {
        if ((int)i == id) continue;
        const DeviceMapping& o = pad ? actions_[i].map.pad : actions_[i].map.pc;
        if (o.mainKey != 0 && SameDev(o, d)) return (int)i;
    }
    return -1;
}

bool Engine::TakeDirty() {
    std::lock_guard<std::mutex> l(mu_);
    bool d = dirty_;
    dirty_ = false;
    return d;
}

// -------------------------------------------------------------- listeners
void Engine::UpdateListener(int id, const std::string& mod, const std::string& purpose, bool registering,
                            const std::vector<int>& vm, const std::vector<int>& vmod) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = std::find_if(listeners_.begin(), listeners_.end(),
                           [&](const Listener& x) { return x.actionID == id && x.modName == mod; });
    if (registering) {
        if (it == listeners_.end()) listeners_.push_back({id, mod, purpose, vm, vmod});
        else { it->purpose = purpose; it->validMain = vm; it->validMod = vmod; }
    } else if (it != listeners_.end()) {
        listeners_.erase(it);
    }
}

size_t Engine::ListenerCount(int id) const {
    std::lock_guard<std::mutex> l(mu_);
    size_t n = 0;
    for (auto& x : listeners_) if (x.actionID == id) ++n;
    return n;
}

std::string Engine::ListenerMod(int id, size_t index) const {
    std::lock_guard<std::mutex> l(mu_);
    size_t n = 0;
    for (auto& x : listeners_)
        if (x.actionID == id) { if (n == index) return x.modName; ++n; }
    return {};
}

void Engine::SetSink(Sink s) { std::lock_guard<std::mutex> l(mu_); sink_ = std::move(s); }

// ---------------------------------------------------------------- bindings
void Engine::Rebuild() {  // mu_ held
    bindings_.clear();
    for (size_t i = 0; i < actions_.size(); ++i) {
        const Mapping& m = actions_[i].map;
        for (int p = 0; p < 2; ++p) {
            const DeviceMapping& d = p ? m.pad : m.pc;
            if (d.mainKey == 0 || d.mainAction == kIgnored) continue;
            if (d.modAction == kGesture) continue;  // gestures / motions are not part of this port yet
            Binding b{};
            b.actionId = (int)i; b.pad = p != 0;
            b.mainKey = d.mainKey; b.modKey = d.modKey;
            b.mainState = d.mainAction; b.modState = d.modAction;
            b.mainTaps = d.mainTaps < 1 ? 1 : d.mainTaps; b.modTaps = d.modTaps < 1 ? 1 : d.modTaps;
            b.hold = HoldOf(m); b.tapWindow = WinOf(m);
            if (b.mainState == kTap) {  // main key is the one being tapped, the modifier is the anchor
                b.tapKey = b.mainKey; b.tapState = kTap; b.requiredTaps = b.mainTaps;
                b.anchorKey = b.modKey; b.anchorState = b.modState;
                if (b.anchorState == kTap) b.anchorState = kPress;  // "tap + tap": the partner just has to be down
            } else if (b.modState == kTap && b.modKey != 0) {  // modifier tapped while main is the anchor
                b.tapKey = b.modKey; b.tapState = kTap; b.requiredTaps = b.modTaps;
                b.anchorKey = b.mainKey; b.anchorState = b.mainState;
            }
            bindings_.push_back(b);
        }
    }
}

// Same state machine as KeyManager::IsConditionMet for non-tap states.
bool Engine::Cond(uint32_t key, int state, double now, float hold, bool asMod) {
    if (key == 0 || state == kIgnored) return true;
    KeyState& s = keys_[key];
    switch (state) {
        case kPress: return asMod ? s.down : (s.down && !s.pressFired);
        case kHold:
            if (asMod) return s.down && (now - s.lastDown) >= hold;
            return s.down && !s.heldFired && (now - s.lastDown) >= hold;
        default: return false;
    }
}

void Engine::Fire(Binding& b, double, std::vector<Pending>& out) {
    out.push_back({EventKind::Triggered, b.actionId, actions_[b.actionId].name, b.isTap()});
}

void Engine::EvalNonTap(uint32_t id, double now, std::vector<Pending>& out) {
    for (auto& b : bindings_) {
        if (b.isTap()) continue;
        if (b.mainKey != id && b.modKey != id) continue;
        const bool modAnchor = b.modKey != 0;  // original: main is the trigger, modifier is the anchor
        if (Cond(b.mainKey, b.mainState, now, b.hold, false) && Cond(b.modKey, b.modState, now, b.hold, modAnchor)) {
            if (b.mainState == kHold) keys_[b.mainKey].heldFired = true;
            if (b.modState == kHold) keys_[b.modKey].heldFired = true;
            if (b.mainState == kPress) keys_[b.mainKey].pressFired = true;
            if (b.modState == kPress) keys_[b.modKey].pressFired = true;
            keys_[b.mainKey].usedAsModifier = true;
            if (b.modKey != 0) keys_[b.modKey].usedAsModifier = true;
            Fire(b, now, out);
            if (b.mainState == kHold || b.modState == kHold || b.mainState == kPress || b.modState == kPress) b.activeHold = true;
        }
    }
}

// Holds have to fire while the key is still down, with no new event.
void Engine::EvalHolds(double now, std::vector<Pending>& out) {
    for (auto& b : bindings_) {
        if (b.isTap()) continue;
        if (b.mainState != kHold && b.modState != kHold) continue;
        if (!keys_[b.mainKey].down) continue;
        if (b.modKey != 0 && !keys_[b.modKey].down) continue;
        EvalNonTap(keys_[b.mainKey].down ? b.mainKey : b.modKey, now, out);
    }
}

void Engine::ResetTapGroup(const Binding& f) {
    for (auto& b : bindings_)
        if (b.isTap() && b.tapKey == f.tapKey && b.pad == f.pad) { b.taps = 0; b.pending = false; }
}

void Engine::OnTapRelease(uint32_t key, double dur, bool wasUsed, double now, std::vector<Pending>& out) {
    for (auto& b : bindings_) {
        if (!b.isTap() || b.tapKey != key) continue;
        const bool isShort = dur < b.hold;
        bool anchorOk = true;
        if (b.anchorKey != 0 && b.anchorState != kIgnored) {
            KeyState& a = keys_[b.anchorKey];
            anchorOk = a.down && (b.anchorState != kHold || (now - a.lastDown) >= b.hold);
        } else if (b.anchorKey == 0) {
            anchorOk = !wasUsed;  // a key already used in a combo is not a plain tap
        }
        if (!isShort || !anchorOk) { b.taps = 0; b.pending = false; continue; }
        if (now - b.lastTapUp > b.tapWindow) b.taps = 0;
        b.taps++;
        b.lastTapUp = now;
        b.pending = false;
        if (b.taps < b.requiredTaps) continue;
        if (b.taps > b.requiredTaps) { b.taps = 0; continue; }
        // exactly the required count: fire now unless a sibling on the same key still needs more taps
        bool longerSibling = false;
        for (auto& o : bindings_)
            if (&o != &b && o.isTap() && o.tapKey == b.tapKey && o.pad == b.pad && o.anchorKey == b.anchorKey &&
                o.anchorState == b.anchorState && o.requiredTaps > b.taps)
                longerSibling = true;
        if (longerSibling) { b.pending = true; b.fireAt = now + b.tapWindow; }
        else { Binding copy = b; Fire(b, now, out); ResetTapGroup(copy); }
    }
}

void Engine::Feed(uint32_t key, bool down, double now) {
    std::vector<Pending> out;
    Sink sink;
    {
        std::lock_guard<std::mutex> l(mu_);
        KeyState& s = keys_[key];
        if (s.down == down) return;  // edge detection: hooks may report the same state many times
        if (down) {
            s.down = true; s.lastDown = now; s.pressFired = false;
            EvalNonTap(key, now, out);
        } else {
            const double dur = now - s.lastDown;
            const bool wasUsed = s.usedAsModifier;
            for (auto& b : bindings_) {
                if (!b.activeHold) continue;
                bool mr = b.mainKey == key && (b.mainState == kHold || b.mainState == kPress);
                bool dr = b.modKey == key && (b.modState == kHold || b.modState == kPress);
                if (mr || dr) { out.push_back({EventKind::Released, b.actionId, actions_[b.actionId].name}); b.activeHold = false; }
            }
            s.down = false; s.lastUp = now; s.heldFired = false; s.usedAsModifier = false;
            OnTapRelease(key, dur, wasUsed, now, out);
            EvalNonTap(key, now, out);
        }
        sink = sink_;
    }
    if (sink) for (auto& p : out) sink(p.kind, p.id, p.name, p.tap);
}

void Engine::Tick(double now) {
    std::vector<Pending> out;
    Sink sink;
    {
        std::lock_guard<std::mutex> l(mu_);
        EvalHolds(now, out);
        for (auto& b : bindings_) {
            if (b.isTap() && b.pending && now >= b.fireAt) {
                if (b.taps == b.requiredTaps) { Binding copy = b; Fire(b, now, out); ResetTapGroup(copy); }
                else { b.pending = false; }
            }
        }
        sink = sink_;
    }
    if (sink) for (auto& p : out) sink(p.kind, p.id, p.name, p.tap);
}

void Engine::ResetInputs() {
    std::lock_guard<std::mutex> l(mu_);
    keys_.clear();
    for (auto& b : bindings_) { b.taps = 0; b.pending = false; b.activeHold = false; }
}

}  // namespace imcore
