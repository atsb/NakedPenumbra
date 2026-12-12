# NakedPenumbra (SDL3 + GLSL migration)

This is the HPL1 engine port for Penumbra: Overture. The platform layer now targets **SDL3** (including SDL3_image and SDL3_ttf) and the programmable renderer uses **standard OpenGL GLSL** instead of NVIDIA Cg.

## Windows build setup (CMake + vcpkg)

The root `CMakeLists.txt` is the build path for Windows, macOS, and Linux. It detects `C:\vcpkg` (or `VCPKG_ROOT` / `$HOME/vcpkg`, bootstrapping vcpkg automatically if none is found), activates the vcpkg toolchain before compiler detection, and uses `vcpkg.json` to install SDL3, SDL3_image, SDL3_ttf, OpenAL Soft, AngelScript, Ogg, Vorbis, Theora, and zlib. All legacy vendored binaries and headers (`Engine/SDK`) have been removed.

### Quick build

1. Install Visual Studio 2026 with the **Desktop development with C++** workload and a recent CMake (the VS 2026 bundle is suitable).
2. Install/checkout vcpkg at `C:\vcpkg`, or set `VCPKG_ROOT` to the path where it is installed.
3. Open a Developer PowerShell/Command Prompt, then run `build-vcpkg.bat` from the repository root. It configures the project and builds the Release configuration by default. Set `BUILD_CONFIG=Debug` before launching it for a Debug build.

You can also open the folder in Visual Studio as a CMake project, or use the `windows-x64-vcpkg` configure preset. For a manual configure/build, run:

```bat
cmake -S . -B build\x64-windows -G "Visual Studio 18 2026" -A x64 ^
  -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake ^
  -DPENUMBRA_VCPKG_ROOT=C:/vcpkg -DVCPKG_TARGET_TRIPLET=x64-windows ^
  -DVCPKG_MANIFEST_MODE=ON -DVCPKG_APPLOCAL_DEPS=ON
cmake --build build\x64-windows --config Release --parallel
```

vcpkg will install the dependencies listed in `vcpkg.json` into the active triplet automatically. Use a clean build directory if switching between x64 and Win32, or between vcpkg triplets. Runtime DLL dependencies from vcpkg are copied next to the executable where supported; the GLSL `core/` assets are copied there as well.

**NewtonPenumbra (64-bit Newton 1.53 source implementation):** `PENUMBRA_USE_SOURCE_NEWTON_PENUMBRA=ON` (default) builds `third_party/NewtonPenumbra/newton_penumbra.cpp` against `third_party/NewtonPenumbra/Newton.h` as the native `NewtonPenumbra` static library for 64-bit Windows, macOS, and Linux builds. Set `PENUMBRA_USE_SOURCE_NEWTON_PENUMBRA=OFF` only if deliberately supplying an external Newton 1.53 library for the target architecture.

## Renderer notes

The new `cGLSLProgram` wrapper links GLSL vertex and fragment stages into normal OpenGL programs, caches linked pairs, replays HPL uniform values, maps texture uniforms/units, supports state matrices, and reports shader compile/link logs. The OpenGL context requests a desktop 2.1 compatibility context because this HPL1 renderer still uses fixed-function matrices and vertex arrays alongside GLSL.

The supplied `programs.zip` added the original Cg source for 52 shader stages. They have now been translated into GLSL 1.20 assets under `core/programs/`, using the original basenames with `.vert` / `.frag` extensions. The translated stages preserve the Cg matrix math, semantic varyings, texture samplers, and `TEXUNIT` bindings; rectangle-texture post effects request `GL_ARB_texture_rectangle`. The renderer no longer links against NVIDIA Cg.

The engine still contains references to shader stages that were **not** present in `programs.zip`. Those missing stages use the built-in compatibility fallback and will not reproduce the original effect fully. The complete list is in `core/programs/UNTRANSLATED_SHADER_REFERENCES.txt`. Install/copy the packaged `core/programs/` directory into the game's resource root beside the existing `core` data. The provided conversion script can be rerun against another directory of Cg files:

```bat
python tools\convert_hpl1_cg_to_glsl.py path\to\cg_programs core\programs
```

Validation performed in this environment: all 52 GLSL stages compiled on Mesa's OpenGL compatibility context, and 21 representative vertex/fragment pairs linked successfully. The full Windows/MSVC game build and in-game rendering were not run here, so driver-specific behavior and exact visual parity still need Windows runtime testing.

## Notes

- SDL3 removed several SDL 1.2 APIs rather than providing a compatibility layer. Window/context management, input events, relative mouse mode, surfaces, pixel formats, SDL_ttf functions, and thread types were moved to SDL3-era APIs.
- SDL3 no longer exposes SDL 1.2 display gamma ramps. `SetGammaCorrection()` currently retains the configured value without applying a hardware gamma ramp.
- The legacy SDL 1.2 headers, import libraries, and runtime DLLs have been removed so the project cannot silently fall back to them. A build could not be run in this Linux container because SDL3/SDL3_image/SDL3_ttf development headers/libraries and MSVC are not installed here.

Original repositories:
- HPL1: https://github.com/FrictionalGames/HPL1Engine
- OALWrapper: https://github.com/FrictionalGames/OALWrapper
- Penumbra: Overture: https://github.com/FrictionalGames/PenumbraOverture


## AngelScript SDK selection

AngelScript is sourced exclusively from the active vcpkg triplet. `AngelScriptVersionCheck.h` rejects versions older than 2.30.0, and `std::string` is registered directly via `stdstring.cpp`.
