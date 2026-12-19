cmake_minimum_required(VERSION 3.25)

# CMake's modern MSVC runtime selection must be enabled before project().
if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

# -----------------------------------------------------------------------------
# Zero-setup vcpkg discovery & optional automatic bootstrap (Windows/macOS/Linux).
# Priority:
#   1. Explicit -DCMAKE_TOOLCHAIN_FILE
#   2. Explicit -DPENUMBRA_VCPKG_ROOT
#   3. Environment variables: VCPKG_ROOT, VCPKG_INSTALLATION_ROOT (GitHub Actions)
#   4. Standard user install path (C:/vcpkg on Windows, $HOME/vcpkg on Unix)
#   5. Automatic local clone & bootstrap under ${CMAKE_BINARY_DIR}/vcpkg
# -----------------------------------------------------------------------------
option(PENUMBRA_AUTO_VCPKG
    "Automatically clone and bootstrap vcpkg into the build directory if no vcpkg installation is found" ON)

if(ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "Android")
    set(PENUMBRA_AUTO_VCPKG OFF CACHE BOOL "" FORCE)
endif()

if(NOT ANDROID AND NOT CMAKE_SYSTEM_NAME STREQUAL "Android" AND NOT CMAKE_TOOLCHAIN_FILE)
    set(_penumbra_vcpkg_candidates "")
    if(DEFINED PENUMBRA_VCPKG_ROOT AND NOT PENUMBRA_VCPKG_ROOT STREQUAL "")
        list(APPEND _penumbra_vcpkg_candidates "${PENUMBRA_VCPKG_ROOT}")
    endif()
    if(DEFINED ENV{VCPKG_ROOT} AND NOT "$ENV{VCPKG_ROOT}" STREQUAL "")
        list(APPEND _penumbra_vcpkg_candidates "$ENV{VCPKG_ROOT}")
    endif()
    if(DEFINED ENV{VCPKG_INSTALLATION_ROOT} AND NOT "$ENV{VCPKG_INSTALLATION_ROOT}" STREQUAL "")
        list(APPEND _penumbra_vcpkg_candidates "$ENV{VCPKG_INSTALLATION_ROOT}")
    endif()
    if(CMAKE_HOST_WIN32)
        list(APPEND _penumbra_vcpkg_candidates "C:/vcpkg")
    elseif(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
        list(APPEND _penumbra_vcpkg_candidates "$ENV{HOME}/vcpkg")
    endif()
    list(APPEND _penumbra_vcpkg_candidates "${CMAKE_BINARY_DIR}/vcpkg")

    set(_penumbra_found_vcpkg "")
    foreach(_candidate IN LISTS _penumbra_vcpkg_candidates)
        if(EXISTS "${_candidate}/scripts/buildsystems/vcpkg.cmake")
            set(_penumbra_found_vcpkg "${_candidate}")
            break()
        endif()
    endforeach()

    if(NOT _penumbra_found_vcpkg AND PENUMBRA_AUTO_VCPKG)
        find_package(Git QUIET)
        if(Git_FOUND)
            set(_penumbra_auto_vcpkg_dir "${CMAKE_BINARY_DIR}/vcpkg")
            message(STATUS "No existing vcpkg found; bootstrapping vcpkg in ${_penumbra_auto_vcpkg_dir}...")
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" clone --depth 1 https://github.com/microsoft/vcpkg.git "${_penumbra_auto_vcpkg_dir}"
                RESULT_VARIABLE _vcpkg_clone_res)
            if(_vcpkg_clone_res EQUAL 0)
                if(CMAKE_HOST_WIN32)
                    execute_process(
                        COMMAND cmd /c bootstrap-vcpkg.bat -disableMetrics
                        WORKING_DIRECTORY "${_penumbra_auto_vcpkg_dir}"
                        RESULT_VARIABLE _vcpkg_boot_res)
                else()
                    execute_process(
                        COMMAND sh bootstrap-vcpkg.sh -disableMetrics
                        WORKING_DIRECTORY "${_penumbra_auto_vcpkg_dir}"
                        RESULT_VARIABLE _vcpkg_boot_res)
                endif()
                if(_vcpkg_boot_res EQUAL 0 AND EXISTS "${_penumbra_auto_vcpkg_dir}/scripts/buildsystems/vcpkg.cmake")
                    set(_penumbra_found_vcpkg "${_penumbra_auto_vcpkg_dir}")
                endif()
            endif()
        endif()
    endif()

    if(_penumbra_found_vcpkg)
        set(PENUMBRA_VCPKG_ROOT "${_penumbra_found_vcpkg}" CACHE PATH
            "Root directory of the vcpkg checkout" FORCE)
        set(CMAKE_TOOLCHAIN_FILE "${_penumbra_found_vcpkg}/scripts/buildsystems/vcpkg.cmake" CACHE FILEPATH
            "vcpkg CMake toolchain file")
        set(VCPKG_MANIFEST_MODE ON CACHE BOOL
            "Use vcpkg.json to install this project's dependencies" FORCE)
        if(CMAKE_HOST_WIN32)
            set(VCPKG_APPLOCAL_DEPS ON CACHE BOOL
                "Copy vcpkg runtime DLL dependencies beside the game executable" FORCE)
        endif()
    endif()
endif()

if(CMAKE_HOST_WIN32 AND NOT DEFINED VCPKG_TARGET_TRIPLET)
    if(CMAKE_GENERATOR_PLATFORM MATCHES "^(Win32|x86)$")
        set(_penumbra_vcpkg_triplet "x86-windows")
    elseif(CMAKE_GENERATOR_PLATFORM MATCHES "^ARM64$")
        set(_penumbra_vcpkg_triplet "arm64-windows")
    else()
        set(_penumbra_vcpkg_triplet "x64-windows")
    endif()
    set(VCPKG_TARGET_TRIPLET "${_penumbra_vcpkg_triplet}" CACHE STRING
        "vcpkg triplet used by NakedPenumbra")
elseif(CMAKE_HOST_APPLE AND NOT DEFINED VCPKG_TARGET_TRIPLET)
    # Use dynamic linkage on macOS so all runtime dependencies are bundled into
    # PenumbraOverture.app/Contents/Frameworks with @rpath install names.
    if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
        set(_penumbra_vcpkg_triplet "arm64-osx-dynamic")
    else()
        set(_penumbra_vcpkg_triplet "x64-osx-dynamic")
    endif()
    set(VCPKG_TARGET_TRIPLET "${_penumbra_vcpkg_triplet}" CACHE STRING
        "vcpkg triplet used by NakedPenumbra")
endif()

if(NOT DEFINED VCPKG_OVERLAY_TRIPLETS)
    set(VCPKG_OVERLAY_TRIPLETS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/vcpkg-triplets" CACHE PATH
        "Overlay vcpkg triplets for cross-platform compatibility")
endif()

project(NakedPenumbra
    VERSION 1.0.0
    DESCRIPTION "Penumbra: Overture HPL1 SDL3 / GLSL port"
    LANGUAGES C CXX
)

if(ANDROID)
    if(NOT DEFINED PENUMBRA_ANDROID_VCPKG_ROOT OR PENUMBRA_ANDROID_VCPKG_ROOT STREQUAL "")
        set(PENUMBRA_ANDROID_VCPKG_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/android/vcpkg_installed" CACHE PATH
            "vcpkg installed root for Android dependencies")
    endif()
    if(ANDROID_ABI STREQUAL "x86_64")
        set(_penumbra_android_triplet "x64-android-release")
    else()
        set(_penumbra_android_triplet "arm64-android-release")
    endif()
    if(NOT DEFINED PENUMBRA_ANDROID_VCPKG_PREFIX OR PENUMBRA_ANDROID_VCPKG_PREFIX STREQUAL "")
        if(EXISTS "${PENUMBRA_ANDROID_VCPKG_ROOT}/${ANDROID_ABI}/${_penumbra_android_triplet}")
            set(_penumbra_android_prefix_default "${PENUMBRA_ANDROID_VCPKG_ROOT}/${ANDROID_ABI}/${_penumbra_android_triplet}")
        else()
            set(_penumbra_android_prefix_default "${PENUMBRA_ANDROID_VCPKG_ROOT}/${_penumbra_android_triplet}")
        endif()
        set(PENUMBRA_ANDROID_VCPKG_PREFIX "${_penumbra_android_prefix_default}" CACHE PATH
            "vcpkg installed prefix for Android dependencies")
    endif()
    if(NOT EXISTS "${PENUMBRA_ANDROID_VCPKG_PREFIX}")
        message(FATAL_ERROR "Android vcpkg prefix not found: ${PENUMBRA_ANDROID_VCPKG_PREFIX}")
    endif()
    list(PREPEND CMAKE_PREFIX_PATH "${PENUMBRA_ANDROID_VCPKG_PREFIX}")
    list(APPEND CMAKE_FIND_ROOT_PATH "${PENUMBRA_ANDROID_VCPKG_PREFIX}")
    set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
    set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
    file(GLOB _penumbra_vcpkg_configs
        "${PENUMBRA_ANDROID_VCPKG_PREFIX}/share/*/*Config.cmake"
        "${PENUMBRA_ANDROID_VCPKG_PREFIX}/share/*/*-config.cmake"
        "${PENUMBRA_ANDROID_VCPKG_PREFIX}/lib/cmake/*/*Config.cmake"
        "${PENUMBRA_ANDROID_VCPKG_PREFIX}/lib/cmake/*/*-config.cmake")
    foreach(_cfg IN LISTS _penumbra_vcpkg_configs)
        get_filename_component(_cfg_dir "${_cfg}" DIRECTORY)
        get_filename_component(_cfg_name "${_cfg}" NAME)
        string(REGEX REPLACE "(Config|-config)\\.cmake$" "" _pkg_name "${_cfg_name}")
        set(${_pkg_name}_DIR "${_cfg_dir}" CACHE PATH "" FORCE)
    endforeach()
endif()

add_compile_definitions(PENUMBRA_CMAKE_BUILD=1)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    # Match the dynamic CRT used by the x64-windows vcpkg triplet.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    add_compile_options(/MP /W3)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS _SCL_SECURE_NO_WARNINGS WIN32)
elseif(APPLE)
    add_compile_definitions(GL_SILENCE_DEPRECATION)
endif()

option(PENUMBRA_COPY_CORE_ASSETS "Copy the GLSL core/programs assets beside the executable" ON)
option(PENUMBRA_COPY_GAME_DATA "Stage the original Penumbra data files beside the executable" ON)

# The source repository deliberately does not include the commercial game's
# graphics/audio/level data. Users can point this at an existing Penumbra:
# Overture install or at a source-tree copy of the game's data files.
if(DEFINED ENV{PENUMBRA_GAME_DATA_DIR} AND NOT "$ENV{PENUMBRA_GAME_DATA_DIR}" STREQUAL "")
    set(_penumbra_game_data_default "$ENV{PENUMBRA_GAME_DATA_DIR}")
else()
    set(_penumbra_game_data_default "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
if(NOT DEFINED PENUMBRA_GAME_DATA_DIR OR PENUMBRA_GAME_DATA_DIR STREQUAL "")
    set(PENUMBRA_GAME_DATA_DIR "${_penumbra_game_data_default}" CACHE PATH
        "Directory containing the original Penumbra data (resources.cfg, config/, textures/, etc.)" FORCE)
else()
    set(PENUMBRA_GAME_DATA_DIR "${PENUMBRA_GAME_DATA_DIR}" CACHE PATH
        "Directory containing the original Penumbra data (resources.cfg, config/, textures/, etc.)")
endif()

option(PENUMBRA_USE_SOURCE_NEWTON_PENUMBRA "Build a native 64-bit source implementation of the Newton 1.53 API used by Penumbra" ON)

set(PENUMBRA_ENGINE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/Engine")
set(PENUMBRA_SOURCES_ROOT "${PENUMBRA_ENGINE_ROOT}/Sources")
set(PENUMBRA_HPL_ROOT "${PENUMBRA_SOURCES_ROOT}/HPL1/HPL")
set(PENUMBRA_OAL_ROOT "${PENUMBRA_SOURCES_ROOT}/OALWrapper/OALWrapper")
set(PENUMBRA_GAME_ROOT "${PENUMBRA_SOURCES_ROOT}/PenumbraOverture/PenumbraOverture")
set(PENUMBRA_NEWTON_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/NewtonPenumbra")

# Find the triplet directory both for classic vcpkg installs and manifest mode.
set(_penumbra_vcpkg_prefixes "")
if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
    list(APPEND _penumbra_vcpkg_prefixes
        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
endif()
if(DEFINED VCPKG_TARGET_TRIPLET AND EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}")
    list(APPEND _penumbra_vcpkg_prefixes
        "${CMAKE_BINARY_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}")
endif()
if(PENUMBRA_VCPKG_ROOT AND VCPKG_TARGET_TRIPLET)
    list(APPEND _penumbra_vcpkg_prefixes
        "${PENUMBRA_VCPKG_ROOT}/installed/${VCPKG_TARGET_TRIPLET}")
endif()
if(ANDROID AND DEFINED PENUMBRA_ANDROID_VCPKG_PREFIX)
    list(APPEND _penumbra_vcpkg_prefixes "${PENUMBRA_ANDROID_VCPKG_PREFIX}")
endif()
list(REMOVE_DUPLICATES _penumbra_vcpkg_prefixes)

set(_penumbra_include_hints "")
set(_penumbra_release_lib_hints "")
set(_penumbra_debug_lib_hints "")
foreach(_prefix IN LISTS _penumbra_vcpkg_prefixes)
    list(APPEND _penumbra_include_hints "${_prefix}/include")
    list(APPEND _penumbra_release_lib_hints "${_prefix}/lib")
    list(APPEND _penumbra_debug_lib_hints "${_prefix}/debug/lib")
endforeach()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PenumbraFindLegacyLibrary.cmake")

# SDL libraries are discovered through their vcpkg CMake package exports.
find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(SDL3_ttf CONFIG REQUIRED)
if(NOT ANDROID)
    find_package(OpenGL REQUIRED)
endif()
# Prefer vcpkg openal-soft CMake config over Apple's deprecated OpenAL.framework.
find_package(OpenAL CONFIG QUIET)
if(NOT OpenAL_FOUND)
    find_package(OpenAL REQUIRED)
endif()
if(NOT WIN32)
    find_package(Threads REQUIRED)
endif()

function(penumbra_choose_target out_var label)
    foreach(_candidate IN LISTS ARGN)
        if(TARGET "${_candidate}")
            set(${out_var} "${_candidate}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    message(FATAL_ERROR
        "Could not determine the CMake target for ${label}. Found packages but none of these targets exists: ${ARGN}")
endfunction()

penumbra_choose_target(PENUMBRA_SDL_TARGET "SDL3"
    SDL3::SDL3 SDL3::SDL3-shared SDL3::SDL3-static)
penumbra_choose_target(PENUMBRA_SDL_IMAGE_TARGET "SDL3_image"
    SDL3_image::SDL3_image SDL3_image::SDL3_image-shared SDL3_image::SDL3_image-static)
penumbra_choose_target(PENUMBRA_SDL_TTF_TARGET "SDL3_ttf"
    SDL3_ttf::SDL3_ttf SDL3_ttf::SDL3_ttf-shared SDL3_ttf::SDL3_ttf-static)

if(NOT TARGET OpenAL::OpenAL)
    message(FATAL_ERROR "OpenAL was found, but the OpenAL::OpenAL target is missing. Install openal-soft using vcpkg.")
endif()
set(PENUMBRA_GLU_TARGET "")
if(ANDROID)
    find_library(PENUMBRA_GLESV3_LIB GLESv3 REQUIRED)
    find_library(PENUMBRA_EGL_LIB EGL REQUIRED)
    find_library(PENUMBRA_LOG_LIB log REQUIRED)
    find_library(PENUMBRA_ANDROID_LIB android REQUIRED)
    find_library(PENUMBRA_OPENSLES_LIB OpenSLES REQUIRED)
    set(PENUMBRA_GL_TARGET ${PENUMBRA_GLESV3_LIB} ${PENUMBRA_EGL_LIB})
else()
    if(NOT TARGET OpenGL::GL)
        message(FATAL_ERROR "CMake could not create OpenGL::GL. Install your platform's OpenGL development package.")
    endif()
    set(PENUMBRA_GL_TARGET OpenGL::GL)
    if(TARGET OpenGL::GLU)
        set(PENUMBRA_GLU_TARGET OpenGL::GLU)
    elseif(NOT APPLE)
        message(FATAL_ERROR "OpenGL GLU was not found. The legacy HPL1 renderer requires GLU (e.g. libglu1-mesa-dev on Linux or Windows SDK on Windows).")
    endif()
endif()

# Dependencies that predate exported modern CMake targets are resolved from vcpkg or system paths.
penumbra_import_legacy_library(Penumbra::Ogg
    PREFIX PENUMBRA_OGG
    HEADER "ogg/ogg.h"
    NAMES ogg libogg)
penumbra_import_legacy_library(Penumbra::Vorbis
    PREFIX PENUMBRA_VORBIS
    HEADER "vorbis/codec.h"
    NAMES vorbis libvorbis)
penumbra_import_legacy_library(Penumbra::VorbisFile
    PREFIX PENUMBRA_VORBISFILE
    HEADER "vorbis/vorbisfile.h"
    NAMES vorbisfile libvorbisfile)
penumbra_import_legacy_library(Penumbra::Theora
    PREFIX PENUMBRA_THEORA
    HEADER "theora/theora.h"
    NAMES theoradec theora libtheora)

# AngelScript is resolved from vcpkg (or modern system package).
unset(PENUMBRA_ANGELSCRIPT_INCLUDE_DIR CACHE)
unset(PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE CACHE)
unset(PENUMBRA_ANGELSCRIPT_LIBRARY_DEBUG CACHE)
find_path(PENUMBRA_ANGELSCRIPT_INCLUDE_DIR
    NAMES angelscript.h
    HINTS ${_penumbra_vcpkg_prefixes}
    PATH_SUFFIXES include)
find_library(PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE
    NAMES angelscript AngelScript
    HINTS ${_penumbra_vcpkg_prefixes}
    PATH_SUFFIXES lib)
find_library(PENUMBRA_ANGELSCRIPT_LIBRARY_DEBUG
    NAMES angelscript AngelScript
    HINTS ${_penumbra_vcpkg_prefixes}
    PATH_SUFFIXES debug/lib lib)
if(NOT PENUMBRA_ANGELSCRIPT_INCLUDE_DIR OR NOT PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE)
    message(FATAL_ERROR
        "AngelScript was not found in the active vcpkg triplet or system paths. Install the 'angelscript' vcpkg dependency.")
endif()
if(NOT PENUMBRA_ANGELSCRIPT_LIBRARY_DEBUG)
    set(PENUMBRA_ANGELSCRIPT_LIBRARY_DEBUG "${PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE}")
endif()
if(NOT TARGET Penumbra::AngelScript)
    add_library(Penumbra::AngelScript UNKNOWN IMPORTED GLOBAL)
endif()
set_target_properties(Penumbra::AngelScript PROPERTIES
    IMPORTED_CONFIGURATIONS "DEBUG;RELEASE;RELWITHDEBINFO;MINSIZEREL"
    IMPORTED_LOCATION_DEBUG "${PENUMBRA_ANGELSCRIPT_LIBRARY_DEBUG}"
    IMPORTED_LOCATION_RELEASE "${PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE}"
    IMPORTED_LOCATION_RELWITHDEBINFO "${PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE}"
    IMPORTED_LOCATION_MINSIZEREL "${PENUMBRA_ANGELSCRIPT_LIBRARY_RELEASE}"
    INTERFACE_INCLUDE_DIRECTORIES "${PENUMBRA_ANGELSCRIPT_INCLUDE_DIR}")

if(PENUMBRA_USE_SOURCE_NEWTON_PENUMBRA)
    # Build the Penumbra-used Newton 1.53 API from source for native 64-bit builds.
    set(PENUMBRA_NEWTON_INCLUDE_DIR "${PENUMBRA_NEWTON_ROOT}" CACHE PATH
        "Newton 1.53 API headers used by the NewtonPenumbra source implementation" FORCE)
    add_library(NewtonPenumbra STATIC
        "${PENUMBRA_NEWTON_ROOT}/newton_penumbra.cpp")
    add_library(Penumbra::Newton ALIAS NewtonPenumbra)
    target_include_directories(NewtonPenumbra PUBLIC "${PENUMBRA_NEWTON_ROOT}")
    target_compile_features(NewtonPenumbra PUBLIC cxx_std_14)
    target_compile_definitions(NewtonPenumbra PUBLIC _NEWTON_USE_LIB=1)
    set_target_properties(NewtonPenumbra PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(MSVC)
        target_compile_options(NewtonPenumbra PRIVATE /W4 /permissive-)
    else()
        target_compile_options(NewtonPenumbra PRIVATE -Wall -Wextra -Wpedantic)
    endif()
else()
    penumbra_import_legacy_library(Penumbra::Newton
        PREFIX PENUMBRA_NEWTON
        HEADER "Newton.h"
        NAMES Newton newton)
endif()

# Resolve OpenAL headers from vcpkg/system paths.
find_path(PENUMBRA_OPENAL_INCLUDE_DIR
    NAMES AL/al.h OpenAL/al.h
    HINTS ${_penumbra_include_hints})

# Resolve source files from their owning directories.
file(GLOB_RECURSE PENUMBRA_HPL_SOURCES CONFIGURE_DEPENDS
    "${PENUMBRA_HPL_ROOT}/*.cpp" "${PENUMBRA_HPL_ROOT}/*.c")
if(WIN32)
    list(FILTER PENUMBRA_HPL_SOURCES EXCLUDE REGEX "Platform/posix\\.cpp$")
else()
    list(FILTER PENUMBRA_HPL_SOURCES EXCLUDE REGEX "Platform/win32\\.cpp$")
endif()
if(ANDROID)
    list(FILTER PENUMBRA_HPL_SOURCES EXCLUDE REGEX "Implementation/GLee\\.c$")
else()
    list(FILTER PENUMBRA_HPL_SOURCES EXCLUDE REGEX "Implementation/HplGLES\\.cpp$")
endif()

file(GLOB_RECURSE PENUMBRA_OAL_SOURCES CONFIGURE_DEPENDS
    "${PENUMBRA_OAL_ROOT}/*.cpp" "${PENUMBRA_OAL_ROOT}/*.c")
file(GLOB_RECURSE PENUMBRA_GAME_SOURCES CONFIGURE_DEPENDS
    "${PENUMBRA_GAME_ROOT}/*.cpp" "${PENUMBRA_GAME_ROOT}/*.c")

if(NOT PENUMBRA_HPL_SOURCES)
    message(FATAL_ERROR "No HPL1 sources were found under ${PENUMBRA_HPL_ROOT}")
endif()
if(NOT PENUMBRA_OAL_SOURCES)
    message(FATAL_ERROR "No OALWrapper sources were found under ${PENUMBRA_OAL_ROOT}")
endif()
if(NOT PENUMBRA_GAME_SOURCES)
    message(FATAL_ERROR "No Penumbra: Overture sources were found under ${PENUMBRA_GAME_ROOT}")
endif()

add_library(OALWrapper STATIC ${PENUMBRA_OAL_SOURCES})
add_library(HPL1 STATIC ${PENUMBRA_HPL_SOURCES})

foreach(_target IN ITEMS OALWrapper HPL1)
    target_compile_features(${_target} PUBLIC cxx_std_14)
    target_compile_definitions(${_target} PRIVATE
        _CRT_SECURE_NO_WARNINGS _SCL_SECURE_NO_WARNINGS)
    if(WIN32)
        target_compile_definitions(${_target} PRIVATE WIN32)
    endif()
    if(APPLE)
        target_compile_definitions(${_target} PRIVATE GL_SILENCE_DEPRECATION)
    endif()
    if(ANDROID)
        target_compile_definitions(${_target} PUBLIC HPL_USE_GLES=1)
        set_target_properties(${_target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endif()
endforeach()

target_include_directories(OALWrapper
    BEFORE PRIVATE
        "${PENUMBRA_OPENAL_INCLUDE_DIR}"
        "${PENUMBRA_OGG_INCLUDE_DIR}"
        "${PENUMBRA_VORBIS_INCLUDE_DIR}"
        "${PENUMBRA_VORBISFILE_INCLUDE_DIR}")
target_include_directories(OALWrapper
    PUBLIC
        "${PENUMBRA_OAL_ROOT}")
target_link_libraries(OALWrapper
    PUBLIC
        ${PENUMBRA_SDL_TARGET}
        OpenAL::OpenAL
        Penumbra::VorbisFile
        Penumbra::Vorbis
        Penumbra::Ogg)

target_include_directories(HPL1
    BEFORE PRIVATE
        "${PENUMBRA_OPENAL_INCLUDE_DIR}"
        "${PENUMBRA_OGG_INCLUDE_DIR}"
        "${PENUMBRA_VORBIS_INCLUDE_DIR}"
        "${PENUMBRA_VORBISFILE_INCLUDE_DIR}"
        "${PENUMBRA_THEORA_INCLUDE_DIR}"
        "${PENUMBRA_ANGELSCRIPT_INCLUDE_DIR}"
        "${PENUMBRA_NEWTON_INCLUDE_DIR}")
target_include_directories(HPL1
    PUBLIC
        "${PENUMBRA_HPL_ROOT}"
        "${PENUMBRA_SOURCES_ROOT}/HPL1"
        "${PENUMBRA_OAL_ROOT}")
target_link_libraries(HPL1
    PUBLIC
        ${PENUMBRA_SDL_TARGET}
        ${PENUMBRA_SDL_IMAGE_TARGET}
        ${PENUMBRA_SDL_TTF_TARGET}
        ${PENUMBRA_GL_TARGET}
        ${PENUMBRA_GLU_TARGET}
        OpenAL::OpenAL
        OALWrapper
        Penumbra::AngelScript
        Penumbra::Newton
        Penumbra::Theora
        Penumbra::Ogg
        Penumbra::Vorbis
        Penumbra::VorbisFile)

if(ANDROID)
    set(_penumbra_android_jni "${CMAKE_CURRENT_SOURCE_DIR}/android/app/src/main/cpp/penumbra_jni.cpp")
    add_library(PenumbraOverture SHARED ${PENUMBRA_GAME_SOURCES} ${_penumbra_android_jni})
    target_compile_definitions(PenumbraOverture PRIVATE HPL_USE_GLES=1)
elseif(WIN32)
    set(_penumbra_win32_resources "")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/PenumbraOverture.rc")
        list(APPEND _penumbra_win32_resources
            "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/PenumbraOverture.rc")
    endif()
    add_executable(PenumbraOverture WIN32 ${PENUMBRA_GAME_SOURCES} ${_penumbra_win32_resources})
elseif(APPLE)
    add_executable(PenumbraOverture MACOSX_BUNDLE ${PENUMBRA_GAME_SOURCES})
else()
    add_executable(PenumbraOverture ${PENUMBRA_GAME_SOURCES})
endif()
target_compile_features(PenumbraOverture PRIVATE cxx_std_14)
target_compile_definitions(PenumbraOverture PRIVATE
    _CRT_SECURE_NO_WARNINGS _SCL_SECURE_NO_WARNINGS)
if(WIN32)
    target_compile_definitions(PenumbraOverture PRIVATE WIN32)
endif()
if(APPLE)
    target_compile_definitions(PenumbraOverture PRIVATE GL_SILENCE_DEPRECATION)
endif()
target_include_directories(PenumbraOverture
    BEFORE PRIVATE
        "${PENUMBRA_OPENAL_INCLUDE_DIR}"
        "${PENUMBRA_OGG_INCLUDE_DIR}"
        "${PENUMBRA_VORBIS_INCLUDE_DIR}"
        "${PENUMBRA_VORBISFILE_INCLUDE_DIR}"
        "${PENUMBRA_THEORA_INCLUDE_DIR}"
        "${PENUMBRA_ANGELSCRIPT_INCLUDE_DIR}"
        "${PENUMBRA_NEWTON_INCLUDE_DIR}")
target_include_directories(PenumbraOverture
    PRIVATE
        "${PENUMBRA_GAME_ROOT}"
        "${PENUMBRA_HPL_ROOT}"
        "${PENUMBRA_SOURCES_ROOT}/HPL1"
        "${PENUMBRA_OAL_ROOT}")
if(ANDROID)
    # Transitive static deps of FreeType (brotli + bzip2) in vcpkg arm64-android-release
    find_library(PENUMBRA_BROTLIDEC_LIB NAMES brotlidec HINTS "${PENUMBRA_ANDROID_VCPKG_PREFIX}/lib")
    find_library(PENUMBRA_BROTLICOMMON_LIB NAMES brotlicommon HINTS "${PENUMBRA_ANDROID_VCPKG_PREFIX}/lib")
    find_library(PENUMBRA_BZ2_LIB NAMES bz2 HINTS "${PENUMBRA_ANDROID_VCPKG_PREFIX}/lib")
    # Keep all SDL3 Android JNI entry points exported from libmain.so.
    # Place --whole-archive BEFORE HPL1/OALWrapper so subsequent lazy references to libSDL3.a
    # do not extract duplicate object files.
    target_link_libraries(PenumbraOverture
        PRIVATE
            -Wl,--whole-archive $<TARGET_FILE:SDL3::SDL3-static> -Wl,--no-whole-archive
            HPL1
            OALWrapper
            ${PENUMBRA_SDL_IMAGE_TARGET}
            ${PENUMBRA_SDL_TTF_TARGET}
            ${PENUMBRA_BROTLIDEC_LIB}
            ${PENUMBRA_BROTLICOMMON_LIB}
            ${PENUMBRA_BZ2_LIB}
            ${PENUMBRA_GL_TARGET}
            ${PENUMBRA_GLU_TARGET}
            OpenAL::OpenAL
            Penumbra::AngelScript
            Penumbra::Newton
            Penumbra::Theora
            Penumbra::VorbisFile
            Penumbra::Vorbis
            Penumbra::Ogg
            ${PENUMBRA_LOG_LIB}
            ${PENUMBRA_ANDROID_LIB}
            ${PENUMBRA_OPENSLES_LIB}
            Threads::Threads
            ${CMAKE_DL_LIBS}
            m)
else()
target_link_libraries(PenumbraOverture
    PRIVATE
        HPL1
        OALWrapper
        ${PENUMBRA_SDL_TARGET}
        ${PENUMBRA_SDL_IMAGE_TARGET}
        ${PENUMBRA_SDL_TTF_TARGET}
        ${PENUMBRA_GL_TARGET}
        ${PENUMBRA_GLU_TARGET}
        OpenAL::OpenAL
        Penumbra::AngelScript
        Penumbra::Newton
        Penumbra::Theora
        Penumbra::VorbisFile
        Penumbra::Vorbis
        Penumbra::Ogg)
endif()

if(ANDROID)
elseif(WIN32)
    target_link_libraries(PenumbraOverture PRIVATE
        wsock32 ws2_32 comctl32 winmm user32 gdi32 shell32 advapi32)
else()
    target_link_libraries(PenumbraOverture PRIVATE
        Threads::Threads ${CMAKE_DL_LIBS})
endif()

if(ANDROID)
    set_target_properties(PenumbraOverture PROPERTIES OUTPUT_NAME "main")
    set(PENUMBRA_COPY_CORE_ASSETS OFF)
    set(PENUMBRA_COPY_GAME_DATA OFF)
else()
# Match the legacy project layout while keeping all generated files in the
# CMake build directory. On macOS, produce a self-contained, standards-compliant
# PenumbraOverture.app bundle with game data in Contents/Resources and runtime
# dependencies in Contents/Frameworks.
set_target_properties(PenumbraOverture PROPERTIES
    OUTPUT_NAME "PenumbraOverture"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:PenumbraOverture>")
foreach(_config IN ITEMS Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${_config}" _config_upper)
    set_target_properties(PenumbraOverture PROPERTIES
        "RUNTIME_OUTPUT_DIRECTORY_${_config_upper}" "${CMAKE_BINARY_DIR}/bin/${_config}")
endforeach()
endif()

if(APPLE)
    if(DEFINED CMAKE_OSX_DEPLOYMENT_TARGET AND NOT CMAKE_OSX_DEPLOYMENT_TARGET STREQUAL "")
        set(PENUMBRA_MACOS_MIN_VERSION "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    else()
        set(PENUMBRA_MACOS_MIN_VERSION "11.0")
    endif()

    set(PENUMBRA_MACOS_ICON "" CACHE FILEPATH
        "Optional path to a macOS .icns application icon bundled into PenumbraOverture.app/Contents/Resources")
    set(_penumbra_macos_icon_file "${PENUMBRA_MACOS_ICON}")
    if(NOT _penumbra_macos_icon_file)
        foreach(_icon_candidate IN ITEMS
            "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/PenumbraOverture.icns"
            "${CMAKE_CURRENT_SOURCE_DIR}/PenumbraOverture.icns"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PenumbraOverture.icns"
            "${PENUMBRA_GAME_DATA_DIR}/PenumbraOverture.icns")
            if(EXISTS "${_icon_candidate}")
                set(_penumbra_macos_icon_file "${_icon_candidate}")
                break()
            endif()
        endforeach()
    endif()

    if(_penumbra_macos_icon_file AND EXISTS "${_penumbra_macos_icon_file}")
        get_filename_component(_penumbra_macos_icon_name "${_penumbra_macos_icon_file}" NAME)
        set(PENUMBRA_MACOS_ICON_PLIST_ENTRY "\n\t<key>CFBundleIconFile</key>\n\t<string>${_penumbra_macos_icon_name}</string>")
    else()
        set(_penumbra_macos_icon_name "")
        set(PENUMBRA_MACOS_ICON_PLIST_ENTRY "")
    endif()

    set_target_properties(PenumbraOverture PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/MacOSXBundleInfo.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "Penumbra Overture"
        MACOSX_BUNDLE_EXECUTABLE_NAME "PenumbraOverture"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.frictionalgames.penumbraoverture"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_COPYRIGHT "Copyright (C) 2006-2010 Frictional Games"
        MACOSX_RPATH TRUE
        BUILD_RPATH "@executable_path/../Frameworks"
        INSTALL_RPATH "@executable_path/../Frameworks"
        BUILD_WITH_INSTALL_RPATH TRUE)

    set(PENUMBRA_RESOURCES_OUTPUT_DIR "$<TARGET_BUNDLE_CONTENT_DIR:PenumbraOverture>/Resources")
    add_custom_command(TARGET PenumbraOverture POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory
            "${PENUMBRA_RESOURCES_OUTPUT_DIR}"
            "$<TARGET_BUNDLE_CONTENT_DIR:PenumbraOverture>/Frameworks"
        COMMENT "Creating standard macOS .app Contents/Resources and Contents/Frameworks directories")

    if(_penumbra_macos_icon_file AND EXISTS "${_penumbra_macos_icon_file}")
        add_custom_command(TARGET PenumbraOverture POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${_penumbra_macos_icon_file}"
                "${PENUMBRA_RESOURCES_OUTPUT_DIR}/${_penumbra_macos_icon_name}"
            COMMENT "Copying macOS application icon into PenumbraOverture.app/Contents/Resources")
    endif()
else()
    set(PENUMBRA_RESOURCES_OUTPUT_DIR "$<TARGET_FILE_DIR:PenumbraOverture>")
endif()

if(PENUMBRA_COPY_CORE_ASSETS)
    add_custom_command(TARGET PenumbraOverture POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/core"
            "${PENUMBRA_RESOURCES_OUTPUT_DIR}/core"
        COMMENT "Copying core shader and texture assets for PenumbraOverture")
endif()

# Stage documentation and license files (README / COPYING) alongside the
# executable (or inside Contents/Resources on macOS before bundle signing).
set(_penumbra_doc_files "")
if(NOT ANDROID)
foreach(_doc_name IN ITEMS README.md README COPYING COPYING.txt LICENSE LICENSE.md LICENSE.txt)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_doc_name}")
        list(APPEND _penumbra_doc_files "${CMAKE_CURRENT_SOURCE_DIR}/${_doc_name}")
        add_custom_command(TARGET PenumbraOverture POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/${_doc_name}"
                "${PENUMBRA_RESOURCES_OUTPUT_DIR}/${_doc_name}"
            COMMENT "Copying ${_doc_name} for PenumbraOverture")
    endif()
endforeach()
endif()

# Stage the game's runtime data when present.
if(PENUMBRA_COPY_GAME_DATA)
    set(_penumbra_game_data_root "${PENUMBRA_GAME_DATA_DIR}")
    if(IS_DIRECTORY "${_penumbra_game_data_root}")
        foreach(_root_file IN ITEMS resources.cfg materials.cfg)
            if(EXISTS "${_penumbra_game_data_root}/${_root_file}")
                add_custom_command(TARGET PenumbraOverture POST_BUILD
                    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        "${_penumbra_game_data_root}/${_root_file}"
                        "${PENUMBRA_RESOURCES_OUTPUT_DIR}/${_root_file}"
                    COMMENT "Staging Penumbra ${_root_file}")
            endif()
        endforeach()
        if(IS_DIRECTORY "${_penumbra_game_data_root}/config")
            add_custom_command(TARGET PenumbraOverture POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_directory
                    "${_penumbra_game_data_root}/config"
                    "${PENUMBRA_RESOURCES_OUTPUT_DIR}/config"
                COMMENT "Staging Penumbra config/ files")
        endif()

        if(EXISTS "${_penumbra_game_data_root}/resources.cfg")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                "${_penumbra_game_data_root}/resources.cfg")
            file(READ "${_penumbra_game_data_root}/resources.cfg" _penumbra_resources_cfg)
            string(REGEX MATCHALL
                "[Pp][Aa][Tt][Hh][ \t\r\n]*=[ \t\r\n]*\"[^\"]+\""
                _penumbra_resource_path_attributes "${_penumbra_resources_cfg}")
            set(_penumbra_resource_dirs "")
            foreach(_attribute IN LISTS _penumbra_resource_path_attributes)
                string(REGEX REPLACE "^[^=]*=[ \t\r\n]*\"" "" _relative_dir "${_attribute}")
                string(REGEX REPLACE "\"$" "" _relative_dir "${_relative_dir}")
                string(REPLACE "\\" "/" _relative_dir "${_relative_dir}")
                string(REGEX REPLACE "^/+" "" _relative_dir "${_relative_dir}")
                string(REGEX REPLACE "/+$" "" _relative_dir "${_relative_dir}")
                cmake_path(NORMAL_PATH _relative_dir)
                if(_relative_dir STREQUAL "" OR _relative_dir STREQUAL ".")
                    continue()
                endif()
                if(IS_ABSOLUTE "${_relative_dir}" OR _relative_dir STREQUAL ".."
                   OR _relative_dir MATCHES "^\\.\\./")
                    message(WARNING
                        "Skipping unsafe/absolute resource path from resources.cfg: '${_relative_dir}'")
                    continue()
                endif()
                list(APPEND _penumbra_resource_dirs "${_relative_dir}")
            endforeach()
            list(REMOVE_DUPLICATES _penumbra_resource_dirs)

            foreach(_relative_dir IN LISTS _penumbra_resource_dirs)
                set(_resource_source "${_penumbra_game_data_root}/${_relative_dir}")
                if(IS_DIRECTORY "${_resource_source}")
                    add_custom_command(TARGET PenumbraOverture POST_BUILD
                        COMMAND "${CMAKE_COMMAND}" -E copy_directory
                            "${_resource_source}"
                            "${PENUMBRA_RESOURCES_OUTPUT_DIR}/${_relative_dir}"
                        COMMENT "Staging Penumbra resource directory ${_relative_dir}")
                endif()
            endforeach()
            message(STATUS "Penumbra game data root: ${_penumbra_game_data_root}")
        else()
            message(STATUS
                "No resources.cfg found in '${_penumbra_game_data_root}'. "
                "The executable will build cleanly; set PENUMBRA_GAME_DATA_DIR to stage commercial game data.")
        endif()
    endif()
endif()

# Finalize self-contained macOS .app bundle AFTER all resources are staged so
# Contents/Frameworks contains every non-system dylib/framework with rewritten
# @rpath install names and the completed bundle is ad-hoc signed.
if(APPLE)
    set(_penumbra_macos_search_dirs "")
    foreach(_prefix IN LISTS _penumbra_vcpkg_prefixes)
        list(APPEND _penumbra_macos_search_dirs
            "${_prefix}/lib"
            "${_prefix}/bin"
            "${_prefix}/debug/lib")
    endforeach()
    list(REMOVE_DUPLICATES _penumbra_macos_search_dirs)
    string(JOIN "," _penumbra_macos_search_dirs_csv ${_penumbra_macos_search_dirs})

    add_custom_command(TARGET PenumbraOverture POST_BUILD
        COMMAND "${CMAKE_COMMAND}"
            "-DAPP_BUNDLE=$<TARGET_BUNDLE_DIR:PenumbraOverture>"
            "-DEXECUTABLE=$<TARGET_FILE:PenumbraOverture>"
            "-DSEARCH_DIRS_CSV=${_penumbra_macos_search_dirs_csv}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleMacOSApp.cmake"
        COMMENT "Bundling macOS Frameworks dependencies and signing PenumbraOverture.app"
        VERBATIM)
endif()

install(TARGETS PenumbraOverture
    BUNDLE DESTINATION .
    RUNTIME DESTINATION .)
if(_penumbra_doc_files)
    install(FILES ${_penumbra_doc_files} DESTINATION .)
endif()

# Ensure the runtime beside the executable is the same OpenAL Soft DLL that
# CMake found through vcpkg on Windows.
if(WIN32)
    set(PENUMBRA_OPENAL_RUNTIME_DLL "")
    foreach(_prefix IN LISTS _penumbra_vcpkg_prefixes)
        if(EXISTS "${_prefix}/bin/OpenAL32.dll")
            set(PENUMBRA_OPENAL_RUNTIME_DLL "${_prefix}/bin/OpenAL32.dll")
            break()
        endif()
    endforeach()
    if(PENUMBRA_OPENAL_RUNTIME_DLL)
        add_custom_command(TARGET PenumbraOverture POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${PENUMBRA_OPENAL_RUNTIME_DLL}"
                "$<TARGET_FILE_DIR:PenumbraOverture>/OpenAL32.dll"
            COMMENT "Copying vcpkg OpenAL Soft runtime beside PenumbraOverture")
    endif()
endif()

# Helpful IDE folder organization.
source_group(TREE "${PENUMBRA_HPL_ROOT}" PREFIX "HPL1" FILES ${PENUMBRA_HPL_SOURCES})
source_group(TREE "${PENUMBRA_OAL_ROOT}" PREFIX "OALWrapper" FILES ${PENUMBRA_OAL_SOURCES})
source_group(TREE "${PENUMBRA_GAME_ROOT}" PREFIX "PenumbraOverture" FILES ${PENUMBRA_GAME_SOURCES})

list(LENGTH PENUMBRA_HPL_SOURCES _penumbra_hpl_source_count)
list(LENGTH PENUMBRA_OAL_SOURCES _penumbra_oal_source_count)
list(LENGTH PENUMBRA_GAME_SOURCES _penumbra_game_source_count)
message(STATUS "Penumbra vcpkg root: ${PENUMBRA_VCPKG_ROOT}")
message(STATUS "Penumbra vcpkg triplet: ${VCPKG_TARGET_TRIPLET}")
message(STATUS "HPL1 source files: ${_penumbra_hpl_source_count}")
message(STATUS "OALWrapper source files: ${_penumbra_oal_source_count}")
message(STATUS "Game source files: ${_penumbra_game_source_count}")
