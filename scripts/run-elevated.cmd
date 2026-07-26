@echo off
rem Launch occam with output captured to a log.
rem
rem Used to run elevated, which is what enables the OpenRGB service restart on
rem hotplug. Start-Process -Verb RunAs cannot redirect output itself, so the
rem redirection has to happen inside the elevated process -- hence this wrapper.
setlocal

set "LOG=%TEMP%\occam-elevated.log"
set "EXE=%~dp0..\build\msvc-x64\bin\Release\occam.exe"

if not exist "%EXE%" (
    echo Build first: scripts\build.cmd Release
    exit /b 1
)

"%EXE%" %* > "%LOG%" 2>&1
