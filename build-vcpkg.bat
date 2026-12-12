@echo off
setlocal EnableExtensions

rem One-command configure + build for the default C:\vcpkg install.
rem Override VCPKG_ROOT, VCPKG_TARGET_TRIPLET, or BUILD_CONFIG in the shell.
if "%VCPKG_ROOT%"=="" set "VCPKG_ROOT=C:\vcpkg"
if "%VCPKG_TARGET_TRIPLET%"=="" set "VCPKG_TARGET_TRIPLET=x64-windows"
if "%BUILD_CONFIG%"=="" set "BUILD_CONFIG=Release"

if not exist "%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" (
    echo [ERROR] vcpkg toolchain was not found at "%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake".
    echo         Install vcpkg at C:\vcpkg or set VCPKG_ROOT to your vcpkg directory.
    exit /b 1
)

set "SOURCE_DIR=%~dp0"
set "BUILD_DIR=%SOURCE_DIR%build\%VCPKG_TARGET_TRIPLET%"

cmake -S "%SOURCE_DIR%" -B "%BUILD_DIR%" ^
  -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake" ^
  -DPENUMBRA_VCPKG_ROOT="%VCPKG_ROOT%" ^
  -DVCPKG_TARGET_TRIPLET="%VCPKG_TARGET_TRIPLET%" ^
  -DVCPKG_MANIFEST_MODE=ON ^
  -DVCPKG_APPLOCAL_DEPS=ON
if errorlevel 1 exit /b %errorlevel%

cmake --build "%BUILD_DIR%" --config "%BUILD_CONFIG%" --parallel
if errorlevel 1 exit /b %errorlevel%

echo.
echo Build complete. Look under "%BUILD_DIR%\bin\%BUILD_CONFIG%".
exit /b 0
