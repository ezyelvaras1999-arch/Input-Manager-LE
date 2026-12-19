# Notices

**Input Manager LE** is a port to Skyrim Legendary Edition (1.9.32.0.8, SKSE 1.7.3) of
**Input Manager** and **Mouse Mode** (Special Edition / CommonLibSSE NG).

- The combo / tap / hold rules (`core/ImCore.cpp`) follow `KeyManager` in the original `Events.cpp`
  (`IsConditionMet`, the key states and the tap handling).
- The public API (`src/InputManagerAPI.h`) keeps the original interface layout, so plugins written
  against it keep their source code.
- Mouse Mode (`src/MouseModeMain.cpp`) follows the original `Hooks.cpp` and `Settings.cpp`, with the
  gamepad filtering done on the XInput state instead of the engine's input queue.

Licence: **GPL-3.0-or-later**, like Input Manager (see `LICENSE`). Mouse Mode ships without a licence
file upstream: get the author's permission before publishing a build of it.

The KHA OS module (`src/CursorFix.cpp`) was written against a specific `KHAOS.dll` build
(`TimeDateStamp 0x6AF616AE`, `SizeOfImage 0xEF000`) and disables itself on any other build.
It does not copy or modify KHA OS. If you publish it, tell the KHA OS author.

## KHA OS page

`src/KhaosPage.cpp` implements the KHA OS plugin contract (v2: `KHAOS_Query`, `KHAOS_SetHosted`, `KHAOS_ToggleMenu`,
`KHAOS_IsMenuOpen`, `KHAOS_RenderFrame`, `KHAOS_ProcessWndProc`) as plain exports declared in that file. The KHA OS headers
(Deno46) are **not** included: they are only distributed with the author's permission. The structure of the bridge (own ImGui
context and DX9 backend, one recursive lock, frame drawn then device objects handed back) follows the approach of the
QuickLoot IE LE bridge by Mhacks79 (GPL-3.0-or-later with exceptions). The KHA OS theme is not followed yet.

## Third-party code

- **Dear ImGui** 1.92.x (`third_party/imgui`), MIT, Copyright (c) 2014-2026 Omar Cornut. Licence in `third_party/imgui/LICENSE.txt`.

Not part of this version: motions, gestures, Papyrus mod events.
