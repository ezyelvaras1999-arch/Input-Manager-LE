# Input Manager LE (+ Mouse Mode)

**Como usar (português): [docs/COMO-USAR.md](docs/COMO-USAR.md).**

**0.10.0:** Papyrus mod events `InputManager_ActionTriggered` / `InputManager_ActionReleased` (strArg = action name, numArg = id), sent through SKSE's own dispatcher; typing mode switches on by itself while a text field has the focus (`AutoTypingMode`); Mouse Mode's Confirm / Cancel act only inside menus (`ConfirmOnlyInMenus`). **0.9.1:** the virtual keyboard opens by itself when the game says a text field has the focus (`InputManager::allowTextInput`), and types characters (`WM_CHAR`) by default: letters sent as keys were read by the game as menu keys and left the text field. `[VirtualKeyboard] Typing` replaces `TextMode`. **0.9.0:** virtual keyboard (mouse and gamepad, layout-aware labels, Shift / Caps, effect *Toggle virtual keyboard*); a delay on *Send a keyboard key* makes short key sequences. **0.8.1:** the monitor hides for the menus named in `HideMenus` (a list of what COUNTS; mods keep menus open all the time, so the old ignore list hid it forever); the Monitor tab is gone (the Settings tab shows the code of the last key you pressed). **0.8.0:** effect *Send a keyboard key* (gamepad buttons / combos can press keyboard keys for keyboard-only mods; keys are added to DirectInput's state and buffered data). **0.7.1:** every key edge was counted twice (DirectInput reports state and buffered data), which doubled letters typed in the page, and the monitor / Monitor tab entries. **0.7.0:** text fields in the KHA OS page are fed from the keys the Input Manager sees (the game does not always give KHA OS `WM_CHAR`); the monitor can hide itself while a game menu is open (`[Hud] HideInMenus`, `IgnoreMenus`); the Present hook draws when EndScene cannot be hooked. **0.6.1:** the overlay hooks the Direct3D functions themselves (the table patch never fired on one setup), the game window search never gives up, and the cursor is also restored from the input thread. **0.6:** actions can do things by themselves (typing mode, key monitor, messages); typing mode; messages on the screen; the monitor draws in two ways. **0.5:** the key monitor draws itself in the game and no longer depends on KHA OS (it used to make KHA OS treat a menu as open, which blocked the game). **0.4:** keyboard / mouse look for the monitor. **0.3:** on-screen key monitor. **0.2:** settings page inside KHA OS, cursor / input fixes. See "KHA OS page" below.

Skyrim **Legendary Edition** (1.9.32.0.8) · SKSE 1.7.3 · 32-bit.

Port of **Input Manager** (combos, taps and holds for keyboard, mouse and gamepad, shared by other mods)
and **Mouse Mode** (gamepad drives the mouse), plus a fix for the **KHA OS double cursor**.

## What works

| | |
|---|---|
| Actions | create, delete, rename, map (PC and gamepad), listeners, same API as the original (V1 + V2) |
| States | press, hold, tap (1-N taps), modifier combos, custom hold / tap times, press and release events |
| Tap rules | a single tap waits for the tap window when a double tap exists on the same key |
| Devices | keyboard + mouse (DirectInput), gamepad (XInput) |
| Mouse Mode | stick = mouse, buttons = click / scroll, other stick = direction, Confirm / Cancel, emergency exit |
| KHA OS | one cursor while KHA OS is open: the Windows cursor is shown and the game stops receiving the mouse |

**Not done:** motions, gestures, and the original's native Papyrus functions (`InputManager.CreateInput`, ...): scripts listen to the mod events, the player creates the action by hand.
Native plugins get events through `InputManagerAPI::RegisterEventCallback`; Papyrus scripts through the mod events above.

## KHA OS page

With KHA OS installed, **Input Manager LE** appears in the KHA OS hub (category *Input*). Tabs:

- **Actions**: every action with its keyboard / mouse and gamepad mapping. Click a key button and press the new key (Esc cancels,
  Backspace clears); pick the gamepad button, the state (Ignored / Tap / Hold / Press), the number of taps, a modifier, custom times.
  A mapping already used by another action is refused with a message. Add, rename and delete actions.
- **Settings**: global hold / tap times and what is hidden from the game while KHA OS is open.
- **Monitor**: shows the code of every key, mouse or gamepad button you press and every action that fires.
- **About**: status counters.

The page keeps its own Dear ImGui (MIT, `third_party/imgui`). Without KHA OS the mod works the same; only the page is missing
(edit `Actions.ini` by hand).

## On-screen key monitor (HUD)

A keyboard and mouse drawn on the screen: slanted key caps that light up while the key is held, a mouse with left / right / middle
button, wheel arrows (scroll up / down) and the two side buttons. Turn it on in the Settings tab (*On-screen key monitor*).

Options (Settings tab, or `Settings.ini` section `[Hud]`): `KeyMonitor`, `AlwaysVisible` (0: only while something is pressed),
`ShowMouse`, `HideInMenus`, `HideMenus`, `Corner` (0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right), `Scale`, `Opacity`.

**Choose your own keys.** `Row1` ... `Row6` describe the key rows, one text line each:

```
offset;code[:label[:width]],code[:label[:width]],...
Row2=0;15:TAB:1.4,16:Q,17:W,18:E
```

`offset` shifts the row to the right (in key widths), `code` is the scan code (the Monitor tab shows the code of any key you press;
mouse buttons are 256 = left, 257 = right, 258 = middle, gamepad buttons are 266 + the XInput value), `label` is optional (a name is
picked from the code) and `width` is in key widths (1 = a normal key). An empty row is skipped. The default layout is F1, TAB Q W E,
A S D, CTRL C V.

It is drawn from a hook on the game's Direct3D 9 device (`EndScene`), with its own Dear ImGui context. It does not use KHA OS,
never reports a menu as open and never blocks the game. (`ReportsOpenToKhaos` from older versions is gone.)

## Virtual keyboard

An on-screen keyboard to type into the game's text fields, with the mouse or the gamepad (D-pad / left stick choose, A types, B backspace,
X space, Y shift, LB / RB cursor left / right, LT caps, RT delete, Start enter, Back close). Open it with the effect
*Toggle virtual keyboard* or from the Settings tab. It types characters posted to the game window (`[VirtualKeyboard] Typing=2`, the default); Backspace, Enter and the arrows are DirectInput keys. `Typing=0` sends
letters as keys, `Typing=1` both. `AutoOpen` (0 never, 1 gamepad only, 2 always) opens it when a text field has the focus. While it is open the game does not get the mouse or the gamepad and
other mods' keyboard hotkeys are silenced (typing mode).

## Typing mode and effects

Each action has a *When it fires* section (Actions tab) with effects: **Toggle typing mode**, **Typing mode while held**,
**Toggle key monitor**, **Show a message** and **Send a keyboard key**. Effects are saved in `Actions.ini` (`EffectCount`, `Effect0Type`, `Effect0Text`).

**Typing mode** (inspired by the Type Mode mod) makes the hotkeys of other mods (SKSE's Papyrus `OnKeyDown`, other plugins that
listen to the game's input) stop seeing the keyboard, so you can type in a text field without firing them. The game and KHA OS keep
receiving every key, so the text field works. While it is on, Input Manager actions stay quiet except the typing-mode ones, and a
"TYPING MODE" label shows on the screen. Messages and this label are drawn even if the key monitor is off.

## Files

The mod folder is `InputManagerLE/SKSE/Plugins/...` (install it as a normal mod, or copy `SKSE` into the game's `Data` folder):

```
SKSE/Plugins/InputManager.dll
SKSE/Plugins/MouseMode.dll
SKSE/Plugins/InputManager/Settings.ini   (created on first run)
SKSE/Plugins/InputManager/Actions.ini    (the actions and their keys)
SKSE/Plugins/InputManager/InputManager.log
SKSE/Plugins/MouseMode/Settings.ini
SKSE/Plugins/MouseMode/MouseMode.log
```

Key codes (same as the original): keyboard = DirectInput scan code (0-255), mouse = 256 + button (wheel up 264, down 265),
gamepad = 266 + XInput mask (A = 266+0x1000, RB = 266+0x200, LT = 266+9, RT = 266+10).
Action states: 0 ignored, 1 tap, 2 hold, 4 press.

`Settings.ini` (`General`): `HoldDuration`, `TapWindow`, `LogEvents` (1 logs every action) and the KHA OS module:
`UnifiedCursor` (0 turns the whole module off), `RestoreHiddenCursor` (hide the Windows cursor again when KHA OS closes), `BlockMouse`, `BlockNavigationKeys` + `NavigationKeys`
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
