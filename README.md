<p align="center">
  <img src="packaging/linux/penumbra-overture.png" alt="NakedPenumbra" width="144" />
</p>

<h1 align="center">NakedPenumbra</h1>

<p align="center">
  <strong>A modern, 64-bit, cross-platform engine resurrection of <em>Penumbra: Overture</em> (HPL1)</strong><br />
  Powered by SDL3 &bull; OpenGL GLSL &amp; OpenGL ES 3.0 &bull; OpenAL Soft &bull; AngelScript &bull; NewtonPenumbra
</p>

<p align="center">
  <a href="../../actions/workflows/build.yml">
    <img src="../../actions/workflows/build.yml/badge.svg" alt="Build Status" />
  </a>
  <a href="../../actions/workflows/release.yml">
    <img src="../../actions/workflows/release.yml/badge.svg" alt="Release Status" />
  </a>
  <a href="COPYING.txt">
    <img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="License: GPLv3" />
  </a>
  <img src="https://img.shields.io/badge/Platforms-Windows%20%7C%20macOS%20%7C%20Linux%20%7C%20Android-2ea44f" alt="Platforms" />
</p>

---

In 2007, *Penumbra: Overture* shipped as a 32-bit title locked to SDL 1.2, NVIDIA's discontinued Cg shader toolkit, FLTK dialog boxes, and a closed-source 32-bit `Newton.dll` (Newton Game Dynamics 1.53). Keeping that stack alive on modern 64-bit x86_64 and ARM64 hardware was practically impossible.

**NakedPenumbra** strips away every obsolete binary dependency and modernizes the entire HPL1 stack from the ground up — running natively on **Windows**, **macOS (Apple Silicon)**, **Linux (AppImage)**, and **Android (Universal `arm64-v8a` + `x86_64` APK)**.

---

## Architecture

```mermaid
flowchart TB
    Game["Penumbra: Overture Gameplay Layer<br/>(Entities, AI, Physics Interactions, Menus, Scripts)"]
    HPL["HPL1 Engine Core<br/>(Scene Graph, Materials, Stencil Shadows, Post-Effects, Resources)"]

    subgraph Backends["Modern Cross-Platform Backends"]
        direction LR
        SDL["SDL3 / SDL3_image / SDL3_ttf<br/>Windowing, Input, Gamepad, Surfaces"]
        GL["OpenGL 2.1 GLSL 1.20 (Desktop)<br/>OpenGL ES 3.0 + HplGLES Layer (Android)"]
        AL["OALWrapper + OpenAL Soft<br/>3D Spatial Audio (WASAPI / CoreAudio / Pulse / OpenSL)"]
        NP["NewtonPenumbra (64-bit C++14)<br/>GJK/EPA, BVH, Sequential-Impulse Solver, CCD"]
        AS["AngelScript 2.39 + Ogg/Vorbis/Theora<br/>Level Scripting &amp; Media"]
    end

    subgraph Android["Android Native Shell (JNI)"]
        direction LR
        Prep["DataPrepActivity<br/>Touch SAF Folder Picker &rarr; Local Storage"]
        Act["PenumbraGameActivity (SDLActivity)<br/>Gamepad / Mouse / Keyboard + 8s Tap System Bars"]
        JNI["penumbra_jni.cpp<br/>Path &amp; Core Shader Staging Bridge"]
    end

    Game --> HPL
    HPL --> SDL
    HPL --> GL
    HPL --> AL
    HPL --> NP
    HPL --> AS
    Prep --> Act
    Act --> JNI
    JNI --> SDL
```

### Key Engineering Changes

- **First SDL3 Port of HPL1:** Migrated window management, OpenGL/GLES context creation, keyboard/mouse/gamepad input, `SDL3_image`, `SDL3_ttf`, threading, clipboard, and URL launching to SDL3. Legacy FLTK and OS-specific glue are gone.
- **Zero NVIDIA Cg — Pure GLSL & OpenGL ES 3.0:** `cGLSLProgram` compiles and links standard GLSL 1.20 shaders on desktop (`core/programs/`). On Android, `HplGLES` provides an OpenGL ES 3.0 compatibility and runtime GLSL ES translator covering matrix stacks, fixed-function attributes, immediate-mode quad batching, 1D/rectangle texture remapping, two-sided stencil shadow volumes, `GL_ANY_SAMPLES_PASSED` halo occlusion queries, and software alpha-test discard.
- **64-bit Newton 1.53 Reimplementation (`NewtonPenumbra`):** [`third_party/NewtonPenumbra/newton_penumbra.cpp`](third_party/NewtonPenumbra/newton_penumbra.cpp) implements the Newton 1.53 C API surface used by HPL1 directly in portable C++14 — GJK/EPA convex collision, BVH-accelerated static level meshes, sequential-impulse contact/joint solving, split positional stabilization, island sleeping, and swept CCD.
- **Full SDL3 Gamepad Support:** Play start-to-finish on Xbox, PlayStation, Switch Pro, or Steam Deck controllers with hot-plug support, analog movement/camera/physics dragging, virtual menu cursor, and a dedicated **Configure Gamepad** rebinding menu alongside mouse and keyboard.
- **Device-Native Resolutions:** The graphics menu dynamically queries the active display's native aspect ratio and supported modes rather than exposing a hardcoded 4:3 desktop table.
- **Zero Vendored SDK Binaries:** Every third-party library (`SDL3`, `SDL3_image`, `SDL3_ttf`, `openal-soft`, `angelscript`, `libogg`, `libvorbis`, `libtheora`, `zlib`) is resolved cleanly through `vcpkg` via [`vcpkg.json`](vcpkg.json).

---

## Platform Matrix

| Platform | Architecture | Graphics Backend | Packaging | CI Artifact |
|---|---|---|---|---|
| **Windows** | `x64` | OpenGL 2.1 (GLSL 1.20) | Portable folder + DLLs | `PenumbraOverture-windows-x64.zip` |
| **macOS** | `arm64` (Apple Silicon) | OpenGL 2.1 (GLSL 1.20) | Self-contained `.app` bundle | `PenumbraOverture-macos-arm64.zip` |
| **Linux** | `x86_64` | OpenGL 2.1 (GLSL 1.20) | Portable `.AppImage` | `PenumbraOverture-linux-x86_64.AppImage` |
| **Android** | `arm64-v8a` + `x86_64` | OpenGL ES 3.0 (`HplGLES`) | Universal `.apk` (API 28–36) | `PenumbraOverture-android-universal.apk` |

---

## Android Port

The Android build lives under [`android/`](android/) and packages both **`arm64-v8a`** and **`x86_64`** native libraries (`libmain.so`) into a single universal APK:

- **Controls:** Full **gamepad**, **USB/Bluetooth mouse**, and **USB/Bluetooth keyboard** support directly through SDL3. Touchscreen-to-mouse synthesis is disabled so screen touches never interfere with gameplay.
- **Touch Data Prep Screen:** On first launch (when game data is not yet present), `DataPrepActivity` lets you pick your *Penumbra: Overture* folder via Android's Storage Access Framework and copies all assets into app local storage (`<filesDir>/gamedata`), automatically staging the bundled GLSL shaders into `<filesDir>/core`. Subsequent launches boot directly into the game.
- **Immersive System Controls:** During gameplay, Android status and navigation bars stay hidden. Tapping the screen reveals system controls for **8 seconds** before automatically hiding them again.
- **Dynamic Orientation:** Supports both **landscape** and **portrait** rotation seamlessly, automatically resizing framebuffers and post-effect targets.

---

## Building From Source

The root [`CMakeLists.txt`](CMakeLists.txt) automatically discovers an existing `vcpkg` installation (`VCPKG_ROOT`, `C:\vcpkg`, or `$HOME/vcpkg`) or clones and bootstraps a local copy into `build/vcpkg`.

### Prerequisites

- **CMake 3.25+** and **Git**
- **Windows:** Visual Studio 2022/2026 with *Desktop development with C++*
- **macOS:** Xcode Command Line Tools + `brew install ninja pkg-config`
- **Linux (Ubuntu/Debian):**
  ```bash
  sudo apt-get install -y \
    build-essential ninja-build pkg-config zip unzip tar curl gettext \
    autoconf automake autoconf-archive libtool bison flex gperf m4 nasm \
    python3-jinja2 libltdl-dev \
    libgl1-mesa-dev libglu1-mesa-dev libegl-dev \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
    libxi-dev libxinerama-dev libxss-dev libxfixes-dev \
    libxrender-dev libxtst-dev \
    libwayland-dev libxkbcommon-dev \
    libudev-dev libasound2-dev libpulse-dev
  ```
- **Android:** Android SDK (API 36), NDK `27.2.12479018`, JDK 21+, and Gradle 9.x

### Desktop Builds

**Windows (x64):**
```bat
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

**macOS (Apple Silicon / Intel):**
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

**Linux (x64 + optional AppImage):**
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
bash cmake/BuildLinuxAppImage.sh
```

### Android Universal APK (`arm64-v8a` + `x86_64`)

```bash
export ANDROID_NDK_HOME="$ANDROID_HOME/ndk/27.2.12479018"

vcpkg install --triplet=arm64-android-release \
  --x-install-root="$PWD/android/vcpkg_installed/arm64-v8a" \
  --overlay-triplets="$PWD/cmake/vcpkg-triplets"

vcpkg install --triplet=x64-android-release \
  --x-install-root="$PWD/android/vcpkg_installed/x86_64" \
  --overlay-triplets="$PWD/cmake/vcpkg-triplets"

cd android
ANDROID_ABIS=arm64-v8a,x86_64 gradle :app:assembleRelease
```

Output: `android/app/build/outputs/apk/release/app-release.apk`

---

## Running With Game Data

This repository contains **source code and translated GLSL shaders only** — none of the commercial *Penumbra: Overture* textures, models, levels, or audio files are included. You need a legitimate copy of the game (Steam, GOG, or retail).

- **Build-time staging (desktop):** pass `-DPENUMBRA_GAME_DATA_DIR="/path/to/Penumbra Overture/redist"` to CMake.
- **Windows:** place `resources.cfg`, `materials.cfg`, `config/`, and asset folders next to `PenumbraOverture.exe` (keeping the built `core/` directory intact).
- **Linux (AppImage):** drop `PenumbraOverture-linux-x86_64.AppImage` next to `resources.cfg` (or set `PENUMBRA_GAME_DATA_DIR`).
- **macOS:** place game data inside `PenumbraOverture.app/Contents/Resources/` (keeping the bundled `core/` folder).
- **Android:** launch the app, tap **Select Game Data Folder** on the Data Prep screen, and select your *Penumbra: Overture* `redist` folder.

---

## Gamepad Defaults

Controller bindings work alongside keyboard and mouse without overwriting them, and every binding can be customized under **Options &rarr; Controls &rarr; Configure Gamepad**:

| Action | Default Gamepad Input |
|---|---|
| Move | Left Stick |
| Look / Drag Doors, Drawers &amp; Valves | Right Stick |
| Interact / Grab / Swing | `RT` (`R2`) |
| Examine / Throw / Secondary | `LT` (`L2`) |
| Jump / Menu Confirm | `A` (`Cross`) |
| Crouch / Menu Back | `B` (`Circle`) |
| Flashlight / Inventory Examine | `X` (`Square`) |
| Glowstick | `Y` (`Triangle`) |
| Sprint (click-latch while moving) | `L3` |
| Interact Mode | `R3` |
| Lean Left / Lean Right | `LB` / `RB` (`L1` / `R1`) |
| Inventory | `Back` / `View` |
| Notebook / Personal Notes *(Grab distance when holding an object)* | `D-Pad Up` / `D-Pad Down` |
| Holster / Look Mode | `D-Pad Left` / `D-Pad Right` |
| Pause / Menu | `Start` / `Menu` |

---

## CMake Options &amp; Diagnostics

| Option / Env Var | Default | Description |
|---|---|---|
| `PENUMBRA_GAME_DATA_DIR` | repo root | Path to an existing *Penumbra: Overture* data directory to stage on desktop builds |
| `PENUMBRA_COPY_GAME_DATA` | `ON` | Stage commercial game data from `PENUMBRA_GAME_DATA_DIR` when present |
| `PENUMBRA_COPY_CORE_ASSETS` | `ON` | Copy translated GLSL `core/` shaders beside the binary |
| `PENUMBRA_USE_SOURCE_NEWTON_PENUMBRA` | `ON` | Build and link the native 64-bit `NewtonPenumbra` static library |
| `PENUMBRA_AUTO_VCPKG` | `ON` | Automatically clone and bootstrap `vcpkg` if no installation is found |
| `NEWTONPENUMBRA_TRACE=1` | unset | Write per-stage physics timings to `NewtonPenumbra.trace.log` |
| `PENUMBRA_STARTUP_TRACE=1` | unset | Write loading-stage timestamps to `PenumbraStartup.trace.log` |

---

## Releases

Pushing a version tag (e.g. `git tag v1.0.0 && git push origin v1.0.0`) automatically triggers [`.github/workflows/release.yml`](.github/workflows/release.yml), builds all four platforms, generates `SHA256SUMS.txt`, and publishes every artifact to the corresponding GitHub Release.

---

## Credits &amp; License

Original open-source releases by **Frictional Games** (GPLv3):
- [HPL1Engine](https://github.com/FrictionalGames/HPL1Engine)
- [OALWrapper](https://github.com/FrictionalGames/OALWrapper)
- [PenumbraOverture](https://github.com/FrictionalGames/PenumbraOverture)

NakedPenumbra preserves the **GPLv3** license of the upstream HPL1 and *Penumbra: Overture* codebases. Commercial game assets remain the property of Frictional Games.
