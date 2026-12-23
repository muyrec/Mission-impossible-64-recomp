# Mission: Impossible 64 Recompiled

A native port of the Nintendo 64 game **Mission: Impossible** (USA) to **Android** and **Windows**.

The game's code is statically recompiled to C with [N64Recomp](https://github.com/N64Recomp/N64Recomp). It then runs natively on the
[N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime), with graphics drawn by [RT64](https://github.com/rt64/rt64) on Vulkan.
There is no emulator.

> **This repository contains no game code or game data.**
> You need your own legally obtained ROM to build or play it. The recompiled
> game code (`RecompiledFuncs/`, `rsp/aspMain.cpp`) is generated on your own machine
> from that ROM and must never be committed.

## Download

| What | Link |
|---|---|
| Source code (zip) | [Download main.zip](https://github.com/muyrec/Mission-impossible-64-recomp/archive/refs/heads/main.zip) |
| Source code (git) | `git clone https://github.com/muyrec/Mission-impossible-64-recomp.git` |
| MI64 Level Editor (Android APK and Windows) | [Mission-impossible-64-level-editor](https://github.com/muyrec/Mission-impossible-64-level-editor) |

**There is no ready-made APK or `.exe` for the game here.** A built copy would contain
code recompiled from the game, so it can't be shared. Build your own from your ROM by following
[BUILDING.md](BUILDING.md). The finished app asks for that same ROM the first time it starts.

**Requirements for the built app**

- Android: Android 9 or later, 64-bit (`arm64-v8a`), Vulkan-capable GPU
- Windows: 64-bit Windows 7 SP1, 8.1, 10 or 11, Vulkan-capable GPU

## Features

- Landscape, full-screen play on Android, with on-screen or gamepad controls
- Xbox and other controller support, with key and button rebinding
- Cheat menu
- Fog and performance tweaks for the heavier levels
- Loads edits made with the [MI64 Level Editor](https://github.com/muyrec/Mission-impossible-64-level-editor) (guards, objects, scenery, scripts, text and sounds)
- Windows build: Windows 7 SP1, 8.1, 10 and 11 (64-bit, Vulkan GPU)

## Supported ROM

| | |
|---|---|
| Game | Mission: Impossible (USA) |
| Format | `.z64` (big-endian) |
| Size | 12 MiB (12,582,912 bytes) |
| SHA-1 | `7546d5df1fc93fed8205a066f1333fd7dd50c1e1` |

Other regions and revisions are not supported.

## Building

See [BUILDING.md](BUILDING.md).

## Credits and license

Based on [Goemon 64: Recompiled](https://github.com/klorfmorf/Goemon64Recomp) and its Android port. Those are in turn built on
[Zelda 64: Recompiled](https://github.com/Zelda64Recomp/Zelda64Recomp), N64Recomp, N64ModernRuntime, RT64 and RmlUi.
Each library under `lib/` keeps its own license.

This project is licensed under the **GNU General Public License v3.0** (see [COPYING](COPYING)).

Mission: Impossible is a trademark of its respective owners. This project is not affiliated with or endorsed by them.
