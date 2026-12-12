# NakedPenumbra

A modern, 64-bit, cross-platform port of **Penumbra: Overture** (HPL1 Engine) running on **SDL3**, **OpenGL GLSL**, **OpenAL Soft**, **AngelScript**, and **NewtonPenumbra**.

In 2007, *Penumbra: Overture* shipped as a 32-bit game built on SDL 1.2, NVIDIA's long-dead Cg shader toolkit, FLTK dialog boxes, and a closed-source 32-bit `Newton.dll` (Newton Game Dynamics 1.53). Keeping that stack alive on modern 64-bit Windows, Linux, or Apple Silicon Macs was practically impossible.

NakedPenumbra strips out every obsolete binary dependency and brings the engine up to date so you can compile and play it natively on **Windows**, **macOS**, and **Linux** without hunting down twenty-year-old SDKs.

---

## What Changed Under the Hood

- **First SDL3 port of Penumbra:** Replaced SDL 1.2 across window management, OpenGL context creation, input, surfaces, `SDL3_image`, `SDL3_ttf`, threading, clipboard, message boxes, and browser launching. Dropped FLTK and legacy OS-specific glue completely.
- **No NVIDIA Cg — pure GLSL:** `cGLSLProgram` compiles and links standard GLSL 1.20 shaders on an OpenGL 2.1 compatibility context. The original Cg shader stages live translated under `core/programs/`, and OpenGL entry points load through `SDL_GL_GetProcAddress` across Windows, macOS, and Linux (no Carbon, AGL, or brittle GLX loader assumptions).
- **64-bit Newton 1.53 reimplementation (`NewtonPenumbra`):** Because Newton 1.53 was closed-source and 32-bit only, [`third_party/NewtonPenumbra/newton_penumbra.cpp`](third_party/NewtonPenumbra/newton_penumbra.cpp) implements the Newton 1.53 C API surface used by HPL1 directly in portable C++14 — including GJK/EPA convex collision, BVH-accelerated static level meshes, sequential-impulse contact and joint solving, split positional stabilization, island sleeping, and swept CCD. Drawers slide, chairs tip, hanging lamps swing, and soft-body pillows settle cleanly on 64-bit x86_64 and ARM64.
- **Full SDL3 Gamepad support:** Plug in an Xbox, PlayStation, Switch Pro, or Steam Deck controller and play from the title screen to the credits. Supports hot-plug/unplug, analog movement and camera/physics dragging, virtual cursor navigation in menus, inventory, notebook, and keypads, adjustable sensitivity/deadzone/invert-Y, and a dedicated **Configure Gamepad** rebinding menu alongside keyboard and mouse.
- **Zero vendored SDK binaries:** The old 32-bit `Engine/SDK` libraries and headers are gone. Everything third-party (`SDL3`, `SDL3_image`, `SDL3_ttf`, `openal-soft`, `angelscript`, `libogg`, `libvorbis`, `libtheora`, `zlib`) comes from `vcpkg` via [`vcpkg.json`](vcpkg.json).
- **Self-contained macOS `.app` bundle:** Building on macOS produces a standard `PenumbraOverture.app` with `Contents/Info.plist`, game assets in `Contents/Resources/`, non-system `.dylib` dependencies rewritten to `@rpath` inside `Contents/Frameworks/`, and ad-hoc code signing for Apple Silicon.

---

## Building From Source

The root [`CMakeLists.txt`](CMakeLists.txt) handles dependency setup automatically. If you already have `vcpkg` installed (`VCPKG_ROOT`, `C:\vcpkg`, or `$HOME/vcpkg`), CMake picks it up; otherwise it clones and bootstraps a local copy into `build/vcpkg` for you.

### Prerequisites

- **CMake 3.25+** and **Git**
- **Windows:** Visual Studio 2022/2026 with the *Desktop development with C++* workload
- **macOS:** Xcode Command Line Tools, plus `brew install ninja pkg-config`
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

### Configure & Compile

**Windows (x64):**
```bat
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```
Output: `build\bin\Release\PenumbraOverture.exe` (or just run `build-vcpkg.bat` from a Developer Prompt).

**macOS (Apple Silicon / Intel):**
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```
Output: `build/bin/Release/PenumbraOverture.app`

**Linux (x64):**
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
# Optional: package a portable AppImage
bash cmake/BuildLinuxAppImage.sh
```
Output: `build/bin/Release/PenumbraOverture` (and `build/dist/PenumbraOverture-x86_64.AppImage` when packaged)

You can also use the included [`CMakePresets.json`](CMakePresets.json) (`windows-x64-vcpkg`, `macos`, `linux-x64`).

---

## Running With Game Data

This repository contains **source code and translated GLSL shaders only** — none of the commercial *Penumbra: Overture* textures, models, levels, or audio files are included. You need a legitimate copy of the game (Steam, GOG, or retail).

You can either point CMake at your existing install at configure time:

```bash
cmake -S . -B build -DPENUMBRA_GAME_DATA_DIR="/path/to/Penumbra Overture/redist"
```

or copy your game's `resources.cfg`, `materials.cfg`, `config/`, and asset folders manually after building:

- **Windows:** place the game data next to `PenumbraOverture.exe` (keeping the built `core/` folder in place so the GLSL shaders stay intact).
- **Linux (AppImage):** drop `PenumbraOverture-x86_64.AppImage` into your Penumbra folder next to `resources.cfg` (or run it from that directory, or set `PENUMBRA_GAME_DATA_DIR`). The AppImage bundles its own GLSL shaders in `usr/share/penumbra/core` and automatically prioritizes them over the original Cg shaders without modifying your install. For a loose binary build, place the game data next to `PenumbraOverture` and keep the built `core/` folder.
- **macOS:** place the game data inside `PenumbraOverture.app/Contents/Resources/` (again keeping the bundled `core/` folder), then launch `PenumbraOverture.app` from Finder or `open build/bin/Release/PenumbraOverture.app`.

---

## Gamepad Defaults

Controller bindings work alongside keyboard and mouse without overwriting them, and every button can be remapped under **Options → Controls → Configure Gamepad**:

| Action | Default Gamepad Input |
|---|---|
| Move | Left Stick |
| Look / Drag Doors, Drawers & Valves | Right Stick |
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

## Useful CMake Options

| Option | Default | Description |
|---|---|---|
| `PENUMBRA_GAME_DATA_DIR` | repo root | Path to an existing Penumbra: Overture data directory to stage on build |
| `PENUMBRA_COPY_GAME_DATA` | `ON` | Stage commercial game data from `PENUMBRA_GAME_DATA_DIR` when present |
| `PENUMBRA_COPY_CORE_ASSETS` | `ON` | Copy the translated GLSL `core/` shaders beside the binary (or into `Contents/Resources`) |
| `PENUMBRA_USE_SOURCE_NEWTON_PENUMBRA` | `ON` | Build and link the native 64-bit `NewtonPenumbra` static library |
| `PENUMBRA_AUTO_VCPKG` | `ON` | Automatically clone and bootstrap `vcpkg` if no installation is found |
| `PENUMBRA_MACOS_ICON` | *(auto)* | Optional `.icns` file bundled into `PenumbraOverture.app/Contents/Resources/` |

---

## Diagnostics

Two opt-in environment variables are available if you ever need to profile physics or startup timings:

- `NEWTONPENUMBRA_TRACE=1` — writes per-stage physics timings to `NewtonPenumbra.trace.log`
- `NEWTONPENUMBRA_TRACE_PAIRS=1` — adds candidate-pair collision diagnostics
- `PENUMBRA_STARTUP_TRACE=1` — writes loading-stage timestamps to `PenumbraStartup.trace.log`

---

## Credits & License

Original open-source releases by **Frictional Games** (GPLv3):
- [HPL1Engine](https://github.com/FrictionalGames/HPL1Engine)
- [OALWrapper](https://github.com/FrictionalGames/OALWrapper)
- [PenumbraOverture](https://github.com/FrictionalGames/PenumbraOverture)

This port preserves the GPLv3 license of the upstream HPL1 and Penumbra: Overture codebases. Commercial game assets remain the property of Frictional Games.
