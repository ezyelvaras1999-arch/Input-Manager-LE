# Input Manager LE (+ Mouse Mode)

Skyrim **Legendary Edition** (1.9.32.0.8) · SKSE 1.7.3 · 32-bit.

Port of **Input Manager** (combos, taps and holds for keyboard, mouse and gamepad, shared by other mods)
and **Mouse Mode** (gamepad drives the mouse), plus a fix for the **KHA OS double cursor**.

## What works in 0.1

| | |
|---|---|
| Actions | create, delete, rename, map (PC and gamepad), listeners, same API as the original (V1 + V2) |
| States | press, hold, tap (1-N taps), modifier combos, custom hold / tap times, press and release events |
| Tap rules | a single tap waits for the tap window when a double tap exists on the same key |
| Devices | keyboard + mouse (DirectInput), gamepad (XInput) |
| Mouse Mode | stick = mouse, buttons = click / scroll, other stick = direction, Confirm / Cancel, emergency exit |
| KHA OS | one cursor while KHA OS is open: the Windows cursor is shown and the game stops receiving the mouse |

**Not in 0.1:** motions, gestures, Papyrus mod events (`InputManager_ActionTriggered`), the settings page inside KHA OS.
Native plugins get events through `InputManagerAPI::RegisterEventCallback` instead.

## Files

```
Data/SKSE/Plugins/InputManager.dll
Data/SKSE/Plugins/MouseMode.dll
Data/SKSE/Plugins/InputManager/Settings.ini   (created on first run)
Data/SKSE/Plugins/InputManager/Actions.ini    (the actions and their keys)
Data/SKSE/Plugins/InputManager/InputManager.log
Data/SKSE/Plugins/MouseMode/Settings.ini
Data/SKSE/Plugins/MouseMode/MouseMode.log
```

Key codes (same as the original): keyboard = DirectInput scan code (0-255), mouse = 256 + button (wheel up 264, down 265),
gamepad = 266 + XInput mask (A = 266+0x1000, RB = 266+0x200, LT = 266+9, RT = 266+10).
Action states: 0 ignored, 1 tap, 2 hold, 4 press.

`Settings.ini` (`General`): `HoldDuration`, `TapWindow`, `LogEvents` (1 logs every action) and the KHA OS module:
`UnifiedCursor` (0 turns the whole module off), `BlockMouse`, `BlockNavigationKeys` + `NavigationKeys`
(default W A S D and the arrows), `BlockConfirmKeys` + `ConfirmKeys` (default E, Space, Enter, numpad Enter),
`BlockPadNavigation` (D-pad and left stick), `BlockPadConfirm` (A). Key lists are DirectInput scan codes.

## Mouse Mode

First run creates the action **Mouse Mode** (gamepad **RB, hold**). Hold RB to switch on / off; **Back** always switches off.
Defaults: right stick = mouse, left stick = direction, LT / RT = left / right click, D-pad up / down = scroll,
RS click = middle click, A = Confirm, B = Cancel. All of it is in `MouseMode/Settings.ini` (codes as above).
Feedback is a system beep (`FeedbackBeep=0` to silence it).

Difference from the original: Confirm / Cancel always send A / B while Mouse Mode is on (the original only does it inside menus).

## KHA OS cursor

With KHA OS open, `KHAOS.dll` hides the Windows cursor and the game keeps moving its own, so two cursors drift apart.
This module shows the Windows cursor (the one KHA OS follows), balances the `ShowCursor` counter when KHA OS closes and
hides the mouse, the navigation keys and the confirm keys (keyboard and gamepad) from the game and its menus meanwhile.
The hiding happens inside the game's own input receivers (gameplay and menus), after KHA OS has been given the events, so KHA OS keeps
receiving everything and the game receives nothing. (Hiding at the DirectInput / XInput level would also blind KHA OS.) It only activates for the KHA OS build named in `NOTICE.md`; the log says if it is idle.
The game's own (frozen) cursor can still be visible under KHA OS if a game menu is open.

## Build

Needs only Visual Studio 2022 (or the GitHub workflow). **No SKSE SDK is used.**

```
cmake -S . -B build -A Win32
cmake --build build --config Release
cmake --install build --config Release --prefix package
```

The workflow in `.github/workflows/build.yml` runs the core tests on Linux and builds the DLLs on Windows;
the artifact **InputManagerLE** is the game layout. `tests/core_tests.cpp` covers the state machine.

## Licence

GPL-3.0-or-later. See `LICENSE` and `NOTICE.md`.
