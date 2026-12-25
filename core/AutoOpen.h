// When to open / close the virtual keyboard on its own, from the game's "a text field has the focus" flag.
#pragma once

namespace imcore {

class AutoOpen {
public:
    enum Action { kNone, kOpen, kClose };
    // mode: 0 off, 1 only while the gamepad is the device in use, 2 always.
    Action Update(double now, bool textInput, bool keyboardOpen, int mode, bool usingPad) {
        if (mode == 0) { autoOpened_ = false; suppressed_ = false; prev_ = textInput; return kNone; }
        if (autoOpened_ && !keyboardOpen) {            // the player closed it: leave it closed until the field is left
            autoOpened_ = false;
            if (textInput) suppressed_ = true;
        }
        if (textInput && !prev_) risenAt_ = now;
        prev_ = textInput;
        if (!textInput) {
            suppressed_ = false; risenAt_ = -1;
            if (autoOpened_ && keyboardOpen) { autoOpened_ = false; return kClose; }
            autoOpened_ = false;
            return kNone;
        }
        // a short debounce: the flag can flicker while menus change
        if (!keyboardOpen && !suppressed_ && risenAt_ >= 0 && now - risenAt_ >= 0.15 && (mode == 2 || usingPad)) {
            autoOpened_ = true;
            return kOpen;
        }
        return kNone;
    }

private:
    bool prev_ = false, autoOpened_ = false, suppressed_ = false;
    double risenAt_ = -1;
};

}  // namespace imcore
