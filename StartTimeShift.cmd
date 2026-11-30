@echo off
rem Prefer the build next to this launcher; also support installed packages.
set "TimeShiftGui=%~dp0bin\x64\TimeShiftGui.exe"
if not exist "%TimeShiftGui%" set "TimeShiftGui=%~dp0x64\TimeShiftGui.exe"
if not exist "%TimeShiftGui%" set "TimeShiftGui=%ProgramFiles%\TimeShift\x64\TimeShiftGui.exe"
if not exist "%TimeShiftGui%" (
    echo TimeShift is not built. Run powershell -ExecutionPolicy Bypass -File build.ps1
    pause
    exit /b 1
)
start "" "%TimeShiftGui%" %*
