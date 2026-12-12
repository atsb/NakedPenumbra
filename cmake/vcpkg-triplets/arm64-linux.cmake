set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)

set(VCPKG_CMAKE_SYSTEM_NAME Linux)

# Disable CMake 4.x automatic C++20 std module synthesis (std.cc / std.compat.cc),
# which breaks under GCC 15 when upstream ports (such as openal-soft) pass -Werror=undef.
set(VCPKG_CMAKE_CONFIGURE_OPTIONS
    "-DCMAKE_CXX_MODULE_STD=OFF"
    "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF"
)
