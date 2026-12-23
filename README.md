# Mission: Impossible 64 Recompiled

A native port of the Nintendo 64 game **Mission: Impossible** (USA) to **Android** and **Windows**.
It isn't an emulator. When the game starts, the app reads the game's code from your ROM and recompiles all
of it into native code for your device with [N64Recomp](https://github.com/N64Recomp/N64Recomp)'s live recompiler,
which takes under a second. That code then runs on [N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime),
with graphics drawn by [RT64](https://github.com/rt64/rt64) on Vulkan.

> **No game code or game data is in this repository or in the apps.**
> The apps contain only a table of where each function sits in the ROM (`src/main/funcmap.inc`:
> names, addresses and sizes). The game's audio microcode is run by an interpreter
> (`src/main/rsp_interp.cpp`) from the copy the game loads out of your ROM. You need your own
> Mission: Impossible (USA) ROM.

## Download

| What | File |
|---|---|
| Android app (APK) | [MI64-Recomp-Android-1.1.2.apk](downloads/MI64-Recomp-Android-1.1.2.apk) |
| Windows program (zip) | [MI64-Recomp-Windows-1.1.2.zip](downloads/MI64-Recomp-Windows-1.1.2.zip) |
| Checksums | [SHA256SUMS.txt](downloads/SHA256SUMS.txt) |
| Source code (zip) | [Download main.zip](https://github.com/muyrec/Mission-impossible-64-recomp/archive/refs/heads/main.zip) |
| MI64 Level Editor (Android and Windows) | [Mission-impossible-64-level-editor](https://github.com/muyrec/Mission-impossible-64-level-editor) |

**Requirements**

- **Android:** Android 9 or later, a 64-bit (`arm64-v8a`) phone or handheld, and a Vulkan GPU. On a phone, tap the APK file to install it.
  Your browser or file manager may ask for permission to install apps first.
- **Windows:** 64-bit Windows 7 SP1, 8.1, 10 or 11 and a graphics card with Vulkan 1.2. Unzip the whole `MI64 Recomp` folder and
  run `MI64Recomp.exe`. If Windows says it protected your PC, choose "More info", then "Run anyway" (the program isn't signed).

The first time you run it, pick your ROM. It's checked, then copied into the app's own folder, so you only do this once.

## Features

- Landscape, full-screen play on Android, with on-screen touch controls or a gamepad
- Xbox and other controllers, keyboard, and full key and button setup
- Cheat menu
- Fog and performance tweaks for the heavier levels
- Loads edits made with the [MI64 Level Editor](https://github.com/muyrec/Mission-impossible-64-level-editor) (guards, objects, scenery, scripts, text and sounds)

## Supported ROM

| | |
|---|---|
| Game | Mission: Impossible (USA) |
| Format | `.z64` (big-endian). `.n64` and `.v64` dumps are converted when you pick them. |
| Size | 12 MiB (12,582,912 bytes) |
| SHA-1 (.z64) | `7546d5df1fc93fed8205a066f1333fd7dd50c1e1` |

Other regions and revisions are refused.

## How it works

- `mi64.us.syms.toml` and `mi64.us.toml` describe the game's functions (address and size) and the
  few hooks the port needs, such as letting other threads run during busy-wait loops and loading Level Editor edits.
  `tools/make_funcmap.py` turns them into `src/main/funcmap.inc`.
- `src/main/live.cpp` reads each function from the ROM at start-up and recompiles it to native code (x86-64 or arm64).
  It inserts the same hooks at the same instructions as the build-time recompiler.
- `src/main/rsp_interp.cpp` runs the audio microcode the game loads from the ROM. It uses the same vector-unit code as
  RSPRecomp's output, and its results match the build-time version sample for sample.
- The small changes to N64Recomp's live recompiler, in `lib/N64ModernRuntime/N64Recomp`, are mid-function hooks,
  correct NaN handling in float comparisons, native calls for runtime-provided libultra functions, and
  32-bit float register writes.

For development, `MI64_LIVE=OFF` builds the C version of the game code generated from your ROM, which is kept out of the
repository. `tools/livetest` runs every game function through both versions, on x86-64 and arm64, and compares the results.
`MI64_AUDIO_COMPARE=ON` compares the microcode interpreter with the recompiled microcode. See [BUILDING.md](BUILDING.md).

## Credits and license

Based on [Goemon 64: Recompiled](https://github.com/klorfmorf/Goemon64Recomp) and its Android port, which build on
[Zelda 64: Recompiled](https://github.com/Zelda64Recomp/Zelda64Recomp), N64Recomp, N64ModernRuntime, RT64 and RmlUi.
Each library under `lib/` keeps its own license.

This project is licensed under the **GNU General Public License v3.0** (see [COPYING](COPYING)).

Mission: Impossible is a trademark of its respective owners. This project is not affiliated with or endorsed by them.
