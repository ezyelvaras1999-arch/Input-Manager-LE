// Saves / loads the action list (names + mappings) as INI.
#pragma once
#include "Ini.h"
#include "ImCore.h"

namespace imcore {

inline void SaveActions(Engine& e, const std::string& path) {
    Ini ini;
    for (size_t i = 0; i < e.ActionCount(); ++i) {
        Mapping m;
        if (!e.GetMapping((int)i, m)) continue;
        IniSection& s = ini.Get(e.ActionName((int)i));
        auto dev = [&](const char* p, const DeviceMapping& d) {
            std::string P = p;
            s.SetInt(P + "MainKey", d.mainKey);   s.SetInt(P + "MainAction", d.mainAction); s.SetInt(P + "MainTaps", d.mainTaps);
            s.SetInt(P + "ModKey", d.modKey);     s.SetInt(P + "ModAction", d.modAction);   s.SetInt(P + "ModTaps", d.modTaps);
        };
        dev("Pc", m.pc); dev("Pad", m.pad);
        s.SetInt("UseCustomTimings", m.useCustomTimings ? 1 : 0);
        s.SetFloat("HoldDuration", m.holdDuration);
        s.SetFloat("TapWindow", m.tapWindow);
        s.SetInt("GamepadGestureStick", m.gamepadGestureStick);
        s.SetInt("EffectCount", (long long)m.effects.size());
        for (size_t k = 0; k < m.effects.size(); ++k) {
            s.SetInt("Effect" + std::to_string(k) + "Type", m.effects[k].type);
            s.Set("Effect" + std::to_string(k) + "Text", m.effects[k].text);
            s.SetInt("Effect" + std::to_string(k) + "Code", m.effects[k].code);
            s.SetInt("Effect" + std::to_string(k) + "Mods", m.effects[k].mods);
            s.SetInt("Effect" + std::to_string(k) + "Mode", m.effects[k].mode);
            s.SetInt("Effect" + std::to_string(k) + "Ms", m.effects[k].ms);
            s.SetInt("Effect" + std::to_string(k) + "Delay", m.effects[k].delay);
        }
    }
    ini.Save(path);
}

inline bool LoadActions(Engine& e, const std::string& path) {
    Ini ini;
    if (!ini.Load(path)) return false;
    for (auto& s : ini.sections) {
        int id = e.FindAction(s.name);
        if (id < 0) id = e.CreateAction(s.name);
        if (id < 0) continue;
        Mapping m;
        auto dev = [&](const char* p, DeviceMapping& d) {
            std::string P = p;
            d.mainKey = (uint32_t)s.GetInt(P + "MainKey", 0);  d.mainAction = s.GetInt(P + "MainAction", 0); d.mainTaps = s.GetInt(P + "MainTaps", 1);
            d.modKey = (uint32_t)s.GetInt(P + "ModKey", 0);    d.modAction = s.GetInt(P + "ModAction", 0);   d.modTaps = s.GetInt(P + "ModTaps", 1);
        };
        dev("Pc", m.pc); dev("Pad", m.pad);
        m.useCustomTimings = s.GetBool("UseCustomTimings", false);
        m.holdDuration = s.GetFloat("HoldDuration", 0.5f);
        m.tapWindow = s.GetFloat("TapWindow", 0.35f);
        m.gamepadGestureStick = s.GetInt("GamepadGestureStick", 0);
        int n = s.GetInt("EffectCount", 0);
        for (int k = 0; k < n && k < 8; ++k) {
            ActionEffect fx;
            fx.type = s.GetInt("Effect" + std::to_string(k) + "Type", 0);
            if (auto* t = s.Find("Effect" + std::to_string(k) + "Text")) fx.text = *t;
            fx.code = s.GetInt("Effect" + std::to_string(k) + "Code", 0);
            fx.mods = s.GetInt("Effect" + std::to_string(k) + "Mods", 0);
            fx.mode = s.GetInt("Effect" + std::to_string(k) + "Mode", kSendFollow);
            fx.ms = s.GetInt("Effect" + std::to_string(k) + "Ms", 80);
            fx.delay = s.GetInt("Effect" + std::to_string(k) + "Delay", 0);
            if (fx.type != kEffectNone) m.effects.push_back(fx);
        }
        e.SetMapping(id, m);
    }
    e.TakeDirty();  // loading is not a change
    return true;
}

}  // namespace imcore
