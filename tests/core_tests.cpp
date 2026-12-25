#include "../core/ImCore.h"
#include "../core/ActionStore.h"
#include <cstdio>
#include <string>
#include <vector>
using namespace imcore;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

struct Rec {
    std::vector<std::string> log;
    void attach(Engine& e) {
        e.SetSink([this](EventKind k, int, const std::string& n, bool) { log.push_back((k == EventKind::Triggered ? "T:" : "R:") + n); });
    }
    int count(const std::string& s) const { int c = 0; for (auto& x : log) if (x == s) ++c; return c; }
};
static Mapping Pc(uint32_t mk, int ma, int mt = 1, uint32_t dk = 0, int da = 0, int dt = 1) {
    Mapping m; m.pc = {mk, ma, mt, dk, da, dt}; return m;
}
constexpr uint32_t A = 30, B = 48, SHIFT = 42;

static void press_fires_on_down() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("P"); e.SetMapping(id, Pc(A, kPress));
    e.Feed(A, true, 1.0);
    CHECK(r.count("T:P") == 1);
    e.Feed(A, true, 1.1);              // repeated state is ignored
    CHECK(r.count("T:P") == 1);
    e.Feed(A, false, 1.2);
    CHECK(r.count("R:P") == 1);        // release event for press/hold
}
static void hold_needs_time() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("H"); e.SetMapping(id, Pc(A, kHold));
    e.Feed(A, true, 1.0);
    e.Tick(1.3); CHECK(r.count("T:H") == 0);
    e.Tick(1.6); CHECK(r.count("T:H") == 1);
    e.Tick(2.0); CHECK(r.count("T:H") == 1);   // fires once per press
    e.Feed(A, false, 2.1); CHECK(r.count("R:H") == 1);
}
static void hold_released_early() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("H"); e.SetMapping(id, Pc(A, kHold));
    e.Feed(A, true, 1.0); e.Feed(A, false, 1.2); e.Tick(2.0);
    CHECK(r.count("T:H") == 0);
}
static void combo_press_with_held_modifier() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("C"); e.SetMapping(id, Pc(A, kPress, 1, SHIFT, kPress));
    e.Feed(A, true, 1.0); e.Feed(A, false, 1.1);
    CHECK(r.count("T:C") == 0);        // modifier not down
    e.Feed(SHIFT, true, 2.0); e.Feed(A, true, 2.1);
    CHECK(r.count("T:C") == 1);
    e.Feed(A, false, 2.2);
    CHECK(r.count("R:C") == 1);
}
static void single_tap() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("T"); e.SetMapping(id, Pc(A, kTap, 1));
    e.Feed(A, true, 1.0); e.Feed(A, false, 1.1);
    CHECK(r.count("T:T") == 1);
}
static void long_press_is_not_tap() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("T"); e.SetMapping(id, Pc(A, kTap, 1));
    e.Feed(A, true, 1.0); e.Feed(A, false, 1.8);
    CHECK(r.count("T:T") == 0);
}
static void double_tap() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("D"); e.SetMapping(id, Pc(A, kTap, 2));
    e.Feed(A, true, 1.0); e.Feed(A, false, 1.05);
    CHECK(r.count("T:D") == 0);
    e.Feed(A, true, 1.2); e.Feed(A, false, 1.25);
    CHECK(r.count("T:D") == 1);
}
static void double_tap_too_slow() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("D"); e.SetMapping(id, Pc(A, kTap, 2));
    e.Feed(A, true, 1.0); e.Feed(A, false, 1.05);
    e.Feed(A, true, 2.0); e.Feed(A, false, 2.05);
    CHECK(r.count("T:D") == 0);
}
static void single_vs_double_on_same_key() {
    Engine e; Rec r; r.attach(e);
    int s = e.CreateAction("S"), d = e.CreateAction("D");
    e.SetMapping(s, Pc(A, kTap, 1)); e.SetMapping(d, Pc(A, kTap, 2));
    // one tap: the single waits for the window, then fires
    e.Feed(A, true, 1.0); e.Feed(A, false, 1.05);
    CHECK(r.count("T:S") == 0);
    e.Tick(1.2); CHECK(r.count("T:S") == 0);
    e.Tick(1.5); CHECK(r.count("T:S") == 1); CHECK(r.count("T:D") == 0);
    // two taps: only the double fires
    r.log.clear();
    e.Feed(A, true, 3.0); e.Feed(A, false, 3.05);
    e.Feed(A, true, 3.2); e.Feed(A, false, 3.25);
    e.Tick(4.0);
    CHECK(r.count("T:D") == 1); CHECK(r.count("T:S") == 0);
}
static void tap_with_held_anchor() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("TA"); e.SetMapping(id, Pc(A, kTap, 1, SHIFT, kHold));
    e.Feed(A, true, 1.0); e.Feed(A, false, 1.05);
    CHECK(r.count("T:TA") == 0);        // shift not held
    e.Feed(SHIFT, true, 2.0);
    e.Feed(A, true, 2.7); e.Feed(A, false, 2.75);   // shift held for 0.7s >= 0.5s
    CHECK(r.count("T:TA") == 1);
}
static void custom_timings() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("H");
    Mapping m = Pc(A, kHold); m.useCustomTimings = true; m.holdDuration = 1.0f; e.SetMapping(id, m);
    e.Feed(A, true, 1.0); e.Tick(1.6); CHECK(r.count("T:H") == 0);
    e.Tick(2.1); CHECK(r.count("T:H") == 1);
}
static void gamepad_mapping_independent() {
    Engine e; Rec r; r.attach(e);
    int id = e.CreateAction("G");
    Mapping m; m.pad = {kGamepadBase + 0x1000, kPress, 1, 0, 0, 1}; e.SetMapping(id, m);
    e.Feed(A, true, 1.0); CHECK(r.count("T:G") == 0);
    e.Feed(kGamepadBase + 0x1000, true, 2.0); CHECK(r.count("T:G") == 1);
}
static void api_semantics() {
    Engine e;
    CHECK(e.CreateAction("") == -1);
    int a = e.CreateAction("X"); CHECK(a == 0);
    CHECK(e.CreateAction("X") == -1);            // duplicate name
    int b = e.CreateAction("Y"); CHECK(b == 1);
    e.SetMapping(a, Pc(A, kPress));
    CHECK(e.FindConflict(b, Pc(A, kPress), false) == a);
    CHECK(e.FindConflict(b, Pc(B, kPress), false) == -1);
    e.UpdateListener(a, "ModA", "p", true, {}, {});
    e.UpdateListener(a, "ModB", "p", true, {}, {});
    CHECK(e.ListenerCount(a) == 2);
    CHECK(!e.DeleteAction(a));                   // two mods listen: refused
    e.UpdateListener(a, "ModB", "", false, {}, {});
    CHECK(e.DeleteAction(a));
    CHECK(e.ActionName(0) == "Y");
}

static void tap_flag_and_sendkey_effect() {
    Engine e;
    std::vector<std::pair<std::string, bool>> seen;
    e.SetSink([&](EventKind k, int, const std::string& n, bool tap) { if (k == EventKind::Triggered) seen.push_back({n, tap}); });
    int t = e.CreateAction("T"), p = e.CreateAction("P");
    Mapping m = Pc(A, kTap, 1);
    m.effects.push_back({kEffectSendKey, "", 33, kModShift | kModCtrl, kSendPulse, 120, 250});
    e.SetMapping(t, m);
    e.SetMapping(p, Pc(B, kPress));
    e.Feed(A, true, 1.0); e.Feed(A, false, 1.05);
    e.Feed(B, true, 2.0);
    CHECK(seen.size() == 2);
    CHECK(seen[0].first == "T" && seen[0].second);       // a tap has no release event: the host must pulse
    CHECK(seen[1].first == "P" && !seen[1].second);
    const std::string path = "/tmp/im_sendkey_test.ini";
    SaveActions(e, path);
    Engine e2; CHECK(LoadActions(e2, path));
    Mapping r; CHECK(e2.GetMapping(e2.FindAction("T"), r));
    CHECK(r.effects.size() == 1);
    CHECK(r.effects[0].type == kEffectSendKey && r.effects[0].code == 33 && r.effects[0].mods == (kModShift | kModCtrl));
    CHECK(r.effects[0].mode == kSendPulse && r.effects[0].ms == 120 && r.effects[0].delay == 250);
}

static void effects_roundtrip() {
    const std::string path = "/tmp/im_effects_test.ini";
    {
        Engine e; int a = e.CreateAction("Typing"); Mapping m; m.pc = {A, kPress, 1, 0, 0, 1};
        m.effects.push_back({kEffectToggleTyping, ""});
        m.effects.push_back({kEffectMessage, "Hello = world"});
        e.SetMapping(a, m);
        SaveActions(e, path);
    }
    Engine e; CHECK(LoadActions(e, path));
    Mapping m; CHECK(e.GetMapping(e.FindAction("Typing"), m));
    CHECK(m.effects.size() == 2);
    CHECK(m.effects[0].type == kEffectToggleTyping);
    CHECK(m.effects[1].type == kEffectMessage && m.effects[1].text == "Hello = world");
}

static void persistence_roundtrip() {
    const std::string path = "/tmp/im_actions_test.ini";
    {
        Engine e; int a = e.CreateAction("Mouse Mode"); Mapping m;
        m.pad = {kGamepadBase + 0x200, kHold, 1, 0, 0, 1}; m.useCustomTimings = true; m.holdDuration = 0.8f;
        e.SetMapping(a, m);
        int b = e.CreateAction("Dodge [Roll]"); e.SetMapping(b, Pc(A, kTap, 2, SHIFT, kHold));
        SaveActions(e, path);
    }
    Engine e; CHECK(LoadActions(e, path));
    CHECK(e.ActionCount() == 2);
    int a = e.FindAction("Mouse Mode"); CHECK(a >= 0);
    Mapping m; CHECK(e.GetMapping(a, m));
    CHECK(m.pad.mainKey == kGamepadBase + 0x200); CHECK(m.pad.mainAction == kHold);
    CHECK(m.useCustomTimings); CHECK(m.holdDuration > 0.79f && m.holdDuration < 0.81f);
    int b = e.FindAction("Dodge [Roll]"); CHECK(b >= 0);
    CHECK(e.GetMapping(b, m)); CHECK(m.pc.mainKey == A && m.pc.mainTaps == 2 && m.pc.modKey == SHIFT && m.pc.modAction == kHold);
    CHECK(!e.TakeDirty());
}

int main() {
    press_fires_on_down(); hold_needs_time(); hold_released_early(); combo_press_with_held_modifier();
    single_tap(); long_press_is_not_tap(); double_tap(); double_tap_too_slow(); single_vs_double_on_same_key();
    tap_with_held_anchor(); custom_timings(); gamepad_mapping_independent(); api_semantics(); persistence_roundtrip(); effects_roundtrip(); tap_flag_and_sendkey_effect();
    std::printf(failures ? "%d FAILED\n" : "all tests passed\n", failures);
    return failures ? 1 : 0;
}
