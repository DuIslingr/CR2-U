# Developing CR2-U

CR2-U is a from-scratch native port of *Chaos Rings II* (Square Enix / Media.Vision, 2012). It is new code, written by
reverse-engineering the Android release (whose library keeps its function names) and checked against the iPad and Vita
releases and reference playthroughs. It follows [CR1:U](https://github.com/DuIslingr/CR1-U) and
[CRO-U](https://github.com/DuIslingr/CRO-U) but has its own engine, because Chaos Rings II runs on Media.Vision's MVGL
library with compiled Squirrel scripts.

The player's guide is the [README](../README.md); this page is for building and working on the port.

## Building from source

```sh
cd engine
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build
build/cr2view
```

Needs a C++17 compiler, CMake and Ninja. SDL3, FreeType and zlib are used from the system or downloaded and built by
CMake. Vulkan needs the Vulkan loader and `glslc`; without them the build is OpenGL only. `ctest --test-dir build` runs
the tests (none need the game's files).

| Platform | How | Renderers and upscalers |
|---|---|---|
| Linux | as above | Vulkan, OpenGL 3.3; FSR 3.1, FSR 4, DLSS (with the SDK) |
| Windows 10+ x64 | MSVC and Ninja from a Developer prompt, with the [Vulkan SDK](https://vulkan.lunarg.com/); or from Linux with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw): `-DCMAKE_TOOLCHAIN_FILE=engine/cmake/llvm-mingw-x86_64.cmake` | Vulkan, OpenGL 3.3; FSR 3.1, FSR 4, DLSS (MSVC, with the SDK) |
| macOS 11+ | Xcode command-line tools, Ninja and the [Vulkan SDK](https://vulkan.lunarg.com/) (MoltenVK is copied into the `.app`); `"-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"` for a universal build | Vulkan (MoltenVK), OpenGL 3.3; FSR 3.1, MetalFX (macOS 13+) |
| Android 7+ (arm64, x86-64) | Android SDK and NDK: SDL at the commit `engine/CMakeLists.txt` fetches in `android/SDL` (`git init android/SDL && cd android/SDL && git fetch --depth 1 https://github.com/libsdl-org/SDL.git 59ccf612c1ee00e3845947503ead7da3f46f6615 && git checkout FETCH_HEAD`), then `gradle assembleRelease` in `android/` | OpenGL ES 3.0 |
| iOS 15+ (iPhone, iPad; arm64) | macOS with Xcode and the [Vulkan SDK](https://vulkan.lunarg.com/) (for glslc), plus a [MoltenVK release](https://github.com/KhronosGroup/MoltenVK/releases)'s `MoltenVK-ios.tar`: `cmake -S engine -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DCR_MOLTENVK=<its MoltenVK folder>`, then build `cr2view` (unsigned: `CODE_SIGNING_ALLOWED=NO`) | Vulkan (MoltenVK, linked in), OpenGL ES 3.0; FSR 3.1, MetalFX (iOS 16+) |

- `-DCR2_GLES=ON` builds the desktop version on OpenGL ES 3.0, as Android runs it.
- Missing glyphs fall back to system fonts (Noto CJK on Linux, Malgun Gothic / Microsoft YaHei on Windows, Apple SD
  Gothic Neo / PingFang on macOS).
- Every push is built for all platforms by `.github/workflows/build.yml`; a `v*` tag publishes a release (its notes:
  `packaging/release-notes.md`). Linux ships as a portable `.tar.gz` with the AppImage beside it, Windows and macOS as
  `.zip`s, Android as an APK and iOS as an unsigned `.ipa`; each desktop download carries `recomplauncher.json`.

Build options, `cr2view`'s debug modes and `cr2tool`'s checks: [ENGINE.md](ENGINE.md). The developer flags are also
listed at the top of `engine/src/viewer/main.cpp`; `cr2view --help` lists only the player's.

### DLSS

Add `-DCR_DLSS_SDK=<NVIDIA's DLSS SDK checkout>` (or put it in `engine/third_party/dlss/`) and copy its runtime next to
the game. NGX is proprietary, so a DLSS build is for your own use only and isn't in the release builds (see
[THIRD_PARTY.md](../THIRD_PARTY.md)).

## Reverse-engineering setup

The analysis and extraction tools in `tools/` work on your own copy of the game; what they make stays local and is never
committed.

- `tools/re_setup.sh` lays the Ghidra groundwork in `re/`: the Android library (x86 and armv7, named), the iPad and Vita
  builds named from it.
- `tools/ghidra/` holds headless scripts: export decompilation and features, match functions across builds, apply names.
- `tools/vita_self.py` turns the Vita's eboot (a fake-signed SELF) into an ELF plus its imports.
- The `tools/gen_*.py` scripts extract the tables the engine needs (as `.inc` files) from the decompilation and the
  library; `tools/sq_bindings.py` the scripts' native API.

The full list of tools is in [ENGINE.md](ENGINE.md).

## Documentation

| | |
|---|---|
| [FEATURES.md](FEATURES.md) | what the port adds over the original |
| [STATUS.md](STATUS.md) | each part of the port, what it follows and what checks it |
| [ENGINE.md](ENGINE.md) | building in detail, `cr2view`'s modes, `cr2tool`'s checks, the tools |
| [CONTROLS.md](CONTROLS.md) | the Vita's buttons as its code reads them, and how a controller maps onto them |
| [OPENING_AUDIT.md](OPENING_AUDIT.md) | the opening, field and battle timing checked call by call against the original |
| [FORMATS.md](FORMATS.md) | the game's file formats |
| [SCRIPTS.md](SCRIPTS.md) | the Squirrel scripts, the native API they call, the game's saves |
| [BATTLE.md](BATTLE.md) | the battle rules and staging |
| [VITA_SAVES.md](VITA_SAVES.md) | importing Vita and iOS saves |

## The repository

| Path | Contents |
|---|---|
| `engine/` | the C++17 / SDL3 engine (`cr2core`), `cr2view` and `cr2tool` |
| `tools/` | analysis and extraction tools; they work on your own copy |
| `android/`, `packaging/` | the Android project; icons, desktop entry, release notes, the download's folders |
| `re/`, `extracted/` | not in the repository: local reverse-engineering output and decoded assets - never commit or share |

No game data goes into the repository: no art, audio, text, scripts or code of the game, nor anything generated from them.
Facts read from the original (file names, flag numbers, screen positions, formula constants, the tables the
`tools/gen_*.py` scripts extract) are kept where the engine needs them.
