# Building Mission: Impossible 64 Recompiled

You build this on **Linux** (or WSL). The same tree produces both the Android APK and the
Windows `.exe`; Windows is cross-compiled with clang and MinGW-w64.

No ROM is needed to build. Nothing derived from a ROM should ever be committed.

## 1. Tools

```bash
sudo apt-get install -y git cmake ninja-build clang lld llvm make python3 zip \
    openjdk-17-jdk-headless mingw-w64
```

For Android you also need the Android SDK (command-line tools are enough), with:

- NDK **27.1.12297006**
- build-tools **35.0.0**
- platform **android-34**

```bash
sdkmanager "ndk;27.1.12297006" "build-tools;35.0.0" "platforms;android-34"
export ANDROID_SDK_ROOT=/path/to/android-sdk
```

## 2. Build the host tool

`file_to_c` runs on your PC during the build. RT64 uses it to embed shaders.

```bash
mkdir -p build-host-tools
c++ -O2 -std=c++17 lib/rt64/src/tools/file_to_c/file_to_c.cpp -o build-host-tools/file_to_c
```

**No ROM is needed to build.** The apps contain no game code. They recompile it from the player's ROM when the game starts.

## 3a. Android

```bash
cmake -S . -B build-android -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=$ANDROID_SDK_ROOT/ndk/27.1.12297006/build/cmake/android.toolchain.cmake \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_shared \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DGOEMON_FILE_TO_C=$PWD/build-host-tools/file_to_c
cmake --build build-android --target Goemon64Recompiled   # builds libMI64.so

android/build_apk.sh build-android    # output: android/out/MI64Recomp.apk
```

`build_apk.sh` signs with `android/debug.keystore`. If that file doesn't exist, it creates a new key.
Keep your own key safe and out of git: Android only installs an update over an existing copy when both are signed with the same key.

The APK contains no game code or data. At first launch it asks you to pick your ROM.

## 3b. Windows (64-bit)

Download the SDL2 MinGW development package (`SDL2-devel-2.30.9-mingw.tar.gz` from the
[SDL releases page](https://github.com/libsdl-org/SDL/releases)) and unpack it, for example into `third_party/`.

```bash
cmake -S . -B build-win64 -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=$PWD/tools/mingw-clang-x64.cmake \
    -DMI64_MINGW=ON -DCMAKE_BUILD_TYPE=Release \
    -DMI64_SDL2_DIR=$PWD/third_party/SDL2-2.30.9/x86_64-w64-mingw32 \
    -DGOEMON_FILE_TO_C=$PWD/build-host-tools/file_to_c
cmake --build build-win64 --target Goemon64Recompiled
```

The output is one statically linked `build-win64/MI64Recomp.exe`, and it needs no DLLs. Put it in a folder
with the `assets` folder and `recompcontrollerdb.txt`. On first launch it asks for your ROM.


## Development builds (optional, need your ROM)

These checks compare the on-device recompiler with N64Recomp's build-time C output. The generated files
(`RecompiledFuncs/`, `rsp/aspMain.cpp`) come from your ROM and must never be committed.

```bash
cp /path/to/your/rom.z64 mi64.us.z64
cmake -S lib/N64ModernRuntime/N64Recomp -B build-host-tools/n64recomp -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-host-tools/n64recomp --target N64Recomp RSPRecomp
./build-host-tools/n64recomp/N64Recomp mi64.us.toml   # writes RecompiledFuncs/*.c
./build-host-tools/n64recomp/RSPRecomp aspMain.toml   # writes rsp/aspMain.cpp
```

- `-DMI64_LIVE=OFF` builds the app with that C code instead of recompiling at start-up.
- `-DMI64_LIVE=OFF -DMI64_AUDIO_COMPARE=ON` runs every audio task through both the microcode interpreter
  and `rsp/aspMain.cpp`, and reports any difference.
- `tools/livetest`: `cmake -S tools/livetest -B build-livetest && ninja -C build-livetest`, then compare the output of
  `build-livetest/livetest mi64.us.z64` with `build-livetest/statictest`. Build it with the NDK as well to check arm64.

If you change `mi64.us.syms.toml` or the `ignored`/`stubs` lists in `mi64.us.toml`, run `python3 tools/make_funcmap.py`.
If you change a `[[patches.hook]]` in `mi64.us.toml`, make the same change in the hook table in `src/main/live.cpp`.

## Helper scripts (`tools/`)

| Script | Purpose |
|---|---|
| `make_funcmap.py` | Regenerates `src/main/funcmap.inc` (function addresses and sizes) from the `.toml` files |
| `gen_syms.py` | Rebuilds `mi64.us.syms.toml` from a splat disassembly of your ROM |
| `fix_branches.py` | Extends functions that branch into shared tail code until N64Recomp accepts them |
| `find_spin_loops.py` | Finds busy-wait loops that need a yield hook |
| `gen_cheats_rml.py` | Regenerates the cheat menu page from `src/game/cheats.cpp` |
| `make_case_shims.py` | Creates the header-case shims the MinGW build needs |

## Don't commit

`.gitignore` already covers these, but check before you push:

- `*.z64`, the ROM
- `RecompiledFuncs/`, `rsp/aspMain.cpp` and `patches/overlay_relocs.h`, generated from the ROM
- `*.keystore`, your signing keys
- `build*/` and `android/out/`, build output
