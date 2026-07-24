@echo off
rem Configure + build occam from a plain shell, without needing the VS IDE.
rem Usage: scripts\build.cmd [Debug|RelWithDebInfo|Release]   (default: Debug)
setlocal

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Debug"

rem Build presets are lower-case; accept the CMake-style config names too.
if /i "%CONFIG%"=="Debug"          set "PRESET=debug"
if /i "%CONFIG%"=="RelWithDebInfo" set "PRESET=relwithdebinfo"
if /i "%CONFIG%"=="Release"        set "PRESET=release"
if not defined PRESET (
    echo [build] Unknown configuration "%CONFIG%" - use Debug, RelWithDebInfo, or Release.
    exit /b 1
)

set "VSWHERE_DIR=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
if not exist "%VSWHERE_DIR%\vswhere.exe" (
    echo [build] vswhere not found - is Visual Studio installed?
    exit /b 1
)

rem Run vswhere from its own directory via an explicit ".\" prefix: quoting a
rem full exe path inside for /f is a cmd parsing trap, and a bare name is not
rem enough because CWD is not always on the executable search path.
rem Clear VSPATH first so a stray value in the caller's environment cannot
rem silently stand in for a failed detection.
set "VSPATH="
pushd "%VSWHERE_DIR%"
for /f "usebackq tokens=*" %%i in (`.\vswhere.exe -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
popd
if not defined VSPATH (
    echo [build] No Visual Studio install with the C++ toolset was found.
    exit /b 1
)

rem vcvars64.bat invokes vswhere by bare name from a directory that is not on
rem PATH, so it prints a harmless "'vswhere.exe' is not recognized" to stderr on
rem some machines while still succeeding. Suppress both streams, and re-run with
rem output visible if it actually fails so real errors are still diagnosable.
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
if errorlevel 1 (
    echo [build] vcvars64.bat failed - re-running with output:
    call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat"
    exit /b 1
)

rem VS ships CMake and Ninja; prefer those over anything on PATH so the build
rem does not depend on a separate standalone CMake install.
set "PATH=%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"

pushd "%~dp0.."
cmake --preset msvc-x64 || (popd & exit /b 1)
cmake --build --preset "%PRESET%" || (popd & exit /b 1)
popd

echo [build] OK - %CONFIG%
endlocal
