# TimeShift build script (MSVC, x64 + x86)
# Usage:  powershell -ExecutionPolicy Bypass -File build.ps1 [-Clean] [-Tools]
param(
    [switch]$Clean,
    [switch]$Tools
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) {
    Write-Host "vswhere.exe not found - is Visual Studio installed?" -ForegroundColor Red
    exit 1
}

$vsPath = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath) | Select-Object -First 1
if (-not $vsPath) {
    $vsPath = (& $vswhere -latest -products * -property installationPath) | Select-Object -First 1
}
if (-not $vsPath) {
    Write-Host "Visual Studio C++ build tools not found" -ForegroundColor Red
    exit 1
}

$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvarsall.bat'
if (-not (Test-Path $vcvars)) {
    Write-Host "vcvarsall.bat not found under $vsPath" -ForegroundColor Red
    exit 1
}

$cflags = '/nologo /O2 /W3 /EHsc /MT /std:c++17 /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DNTDDI_VERSION=0x0A000000 /D_CRT_SECURE_NO_WARNINGS /Isrc /Isrc\common /Isrc\hook /Isrc\gui'

if ($Clean) {
    foreach ($name in @('bin', 'build')) {
        $target = [IO.Path]::GetFullPath((Join-Path $root $name))
        if ([IO.Path]::GetDirectoryName($target) -ne [IO.Path]::GetFullPath($root)) {
            throw "Clean target is outside the project: $target"
        }
        if (Test-Path -LiteralPath $target) {
            Remove-Item -LiteralPath $target -Recurse -Force
        }
    }
}

foreach ($d in @('bin\x64', 'bin\x86',
                 'build\obj\x64\hook', 'build\obj\x64\monitor', 'build\obj\x64\gui',
                 'build\obj\x64\probe',
                 'build\obj\x64\tests',
                 'build\obj\x64\guitests',
                 'build\obj\x86\hook', 'build\obj\x86\inject', 'build\obj\x86\probe')) {
    New-Item -ItemType Directory -Force -Path (Join-Path $root $d) | Out-Null
}

function Invoke-Batch([string]$arch, [string]$commands) {
    $tmp = Join-Path $env:TEMP ("tsbuild_" + [guid]::NewGuid().ToString('N') + ".bat")
    $text = @"
@echo off
cd /d "$root"
rem Avoid cmd.exe's 8191-character limit when vcvars extends a long host PATH.
set "PATH=%SystemRoot%\System32;%SystemRoot%;%SystemRoot%\System32\Wbem"
call "$vcvars" $arch >nul
rem Some cmd AutoRun commands print into vcvars' nested FOR /F calls. Verify
rem the required tools rather than rejecting an otherwise usable environment.
where cl.exe >nul 2>nul
if errorlevel 1 exit /b 1
where rc.exe >nul 2>nul
if errorlevel 1 exit /b 1
$commands
"@
    Set-Content -Path $tmp -Value $text -Encoding OEM
    try {
        & cmd.exe /d /c "`"$tmp`""
        $code = $LASTEXITCODE
    } finally {
        Remove-Item -LiteralPath $tmp -ErrorAction SilentlyContinue
    }
    if ($code -ne 0) { throw "build failed for $arch (exit code $code)" }
}

$x64 = @"
rc /nologo /fo build\obj\x64\gui\ui.res src\gui\ui.rc
if errorlevel 1 exit /b 1
cl $cflags /LD /Fe:bin\x64\TimeShiftHook64.dll src\common\ts_common.cpp src\common\ts_inject.cpp src\hook\dll_main.cpp src\hook\iat_hook.cpp src\hook\time_hook.cpp src\hook\child_hook.cpp /Fo:build\obj\x64\hook\ /link /INCREMENTAL:NO
if errorlevel 1 exit /b 1
cl $cflags /Fe:bin\x64\TimeShift.exe src\common\ts_common.cpp src\common\ts_time.cpp src\common\ts_inject.cpp src\common\ts_engine.cpp src\monitor\main.cpp /Fo:build\obj\x64\monitor\ /link /INCREMENTAL:NO
if errorlevel 1 exit /b 1
cl $cflags /Fe:bin\x64\TimeShiftGui.exe src\common\ts_common.cpp src\common\ts_time.cpp src\common\ts_inject.cpp src\common\ts_engine.cpp src\gui\main.cpp build\obj\x64\gui\ui.res /Fo:build\obj\x64\gui\ /link /INCREMENTAL:NO /SUBSYSTEM:WINDOWS /MANIFEST:EMBED
if errorlevel 1 exit /b 1
cl $cflags /Fe:bin\x64\TimeProbe.exe src\probe\probe.cpp src\common\ts_time.cpp /Fo:build\obj\x64\probe\ /link /INCREMENTAL:NO
if errorlevel 1 exit /b 1
cl $cflags /Fe:bin\x64\TimeShiftTests.exe tests\time_tests.cpp src\common\ts_time.cpp src\common\ts_common.cpp /Fo:build\obj\x64\tests\ /link /INCREMENTAL:NO
if errorlevel 1 exit /b 1
cl $cflags /Fe:bin\x64\TimeShiftGuiTests.exe tests\gui_tests.cpp src\common\ts_common.cpp src\common\ts_time.cpp src\common\ts_inject.cpp src\common\ts_engine.cpp build\obj\x64\gui\ui.res /Fo:build\obj\x64\guitests\ /link /INCREMENTAL:NO /SUBSYSTEM:CONSOLE
if errorlevel 1 exit /b 1
"@

$x86 = @"
cl $cflags /LD /Fe:bin\x86\TimeShiftHook32.dll src\common\ts_common.cpp src\common\ts_inject.cpp src\hook\dll_main.cpp src\hook\iat_hook.cpp src\hook\time_hook.cpp src\hook\child_hook.cpp /Fo:build\obj\x86\hook\ /link /INCREMENTAL:NO
if errorlevel 1 exit /b 1
cl $cflags /Fe:bin\x86\TimeShiftInject32.exe src\common\ts_common.cpp src\common\ts_inject.cpp src\inject32\main.cpp /Fo:build\obj\x86\inject\ /link /INCREMENTAL:NO
if errorlevel 1 exit /b 1
cl $cflags /Fe:bin\x86\TimeProbe32.exe src\probe\probe.cpp src\common\ts_time.cpp /Fo:build\obj\x86\probe\ /link /INCREMENTAL:NO
if errorlevel 1 exit /b 1
"@

Write-Host "=== building x64 ===" -ForegroundColor Cyan
Invoke-Batch 'x64' $x64

Write-Host "=== building x86 ===" -ForegroundColor Cyan
Invoke-Batch 'x86' $x86

if ($Tools) {
    Write-Host "=== building dev tools ===" -ForegroundColor Cyan
    $toolsBatch = @"
if not exist build\tools mkdir build\tools
cl /nologo /O2 /W3 /MT /utf-8 /Fe:build\tools\shot.exe /Fo:build\tools\ tools\shot.cpp
if errorlevel 1 exit /b 1
cl /nologo /O2 /W3 /MT /utf-8 /Fe:build\tools\click.exe /Fo:build\tools\ tools\click.cpp
if errorlevel 1 exit /b 1
"@
    Invoke-Batch 'x64' $toolsBatch
}

Write-Host ""
Get-ChildItem (Join-Path $root 'bin') -Recurse -File |
    Sort-Object FullName |
    ForEach-Object { "{0,-40} {1,10:N0}  bytes" -f $_.FullName.Substring($root.Length + 1), $_.Length }

Write-Host "Build OK" -ForegroundColor Green
exit 0
