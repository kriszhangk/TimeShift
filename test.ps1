# TimeShift automated checks. Run:  powershell -ExecutionPolicy Bypass -File test.ps1
param([switch]$SkipGui, [switch]$SkipGuiSelfTest)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$exe = Join-Path $root 'bin\x64\TimeShift.exe'
$probe = Join-Path $root 'bin\x64\TimeProbe.exe'
$probe32 = Join-Path $root 'bin\x86\TimeProbe32.exe'

$script:passed = 0
$script:failed = 0

function Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) {
        $script:passed++
        Write-Host ("[PASS] {0}" -f $name) -ForegroundColor Green
    } else {
        $script:failed++
        Write-Host ("[FAIL] {0}" -f $name) -ForegroundColor Red
        if ($detail) { Write-Host ("       " + $detail) }
    }
}

function Run-Capture([string[]]$arguments) {
    $out = & $exe @arguments 2>&1 | Out-String
    return $out
}

# Explicit process arguments avoid Windows PowerShell native-command marshalling
# differences. Keep a timeout so a broken probe cannot hang the suite.
function Invoke-Probe([string]$path) {
    $capture = Join-Path $env:TEMP ('timeshift-probe-' + [guid]::NewGuid().ToString('N') + '.out')
    $parameters = @($args | ForEach-Object { '"' + $_ + '"' })
    $startOptions = @{FilePath=$path; PassThru=$true; WindowStyle='Hidden'; RedirectStandardOutput=$capture}
    if ($parameters.Count) { $startOptions.ArgumentList = $parameters }
    $process = Start-Process @startOptions
    try {
        if (-not $process.WaitForExit(15000)) {
            Stop-Process -Id $process.Id -Force
            throw "Probe timed out: $path"
        }
        return Get-Content -LiteralPath $capture -Raw -Encoding UTF8
    } finally { Remove-Item -LiteralPath $capture -ErrorAction SilentlyContinue }
}

foreach ($file in @($exe, $probe, $probe32)) {
    if (-not (Test-Path -LiteralPath $file)) { throw "Missing $file; run build.ps1 first" }
}
& (Join-Path $root 'bin\x64\TimeShiftTests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Time parsing regression tests failed' }
& (Join-Path $root 'bin\x64\TimeShiftGuiTests.exe')
if ($LASTEXITCODE -ne 0) { throw 'GUI mode/elevation regression tests failed' }

Write-Host "=== TimeShift test suite ===" -ForegroundColor Cyan

# Reject malformed options before starting a target.
foreach ($option in @('--interval', '--delay', '--max-injections', '--log-level')) {
    foreach ($value in @('abc', '10oops', '99999999999999999999', '-1')) {
        $null = Run-Capture @('run', $option, $value, '--', $probe)
        Check "reject $option $value" ($LASTEXITCODE -eq 2) ''
    }
}
$forwarded = Run-Capture @('run', '--wait', '--time', '2020-05-01 12:00:00', '--', $env:ComSpec, '/d', '/c', 'echo', '--help', '--config', 'missing.ini')
Check 'target options stay after --' ($forwarded -match '--help --config missing.ini' -and $forwarded -match '\[\+\]') $forwarded

# 1. probe works without injection (real time)
$real = Invoke-Probe $probe 2>&1 | Out-String
Check "probe runs standalone" ($real -match 'RESULT local=\d{4}-\d{2}-\d{2}') ''

# 2. run mode, offset, x64
$out = Run-Capture @('run', '--wait', '--time', '2020-05-01 12:00:00', '--', $probe)
Check "run mode offset x64" ($out -match 'RESULT local=2020-05-01 12:00') $out

# 3. all APIs agree on the fake date
$apiLines = @('GetLocalTime', 'GetSystemTimeAsFileTime', 'GetSystemTimePrecise', 'NtQuerySystemTime', 'time\(\)', 'system_clock')
$allFake = $true
foreach ($api in $apiLines) {
    if ($out -notmatch ($api + '\s*:\s*2020-05-01')) { $allFake = $false }
}
Check "all time APIs virtualized" $allFake $out

# 4. freeze mode: identical time in two samples 1.2s apart
$freeze = Run-Capture @('run', '--wait', '--mode', 'freeze', '--time', '2020-05-01 12:00:00', '--', $probe, '--loop', '2', '--sleep', '1200')
$matches = [regex]::Matches($freeze, 'RESULT local=([0-9\-]+ [0-9:.]+)')
Check "freeze keeps the clock still" ($matches.Count -eq 2 -and $matches[0].Groups[1].Value -eq $matches[1].Groups[1].Value) $freeze

# 5. offset mode: clock advances
$offset = Run-Capture @('run', '--wait', '--time', '2020-05-01 12:00:00', '--', $probe, '--loop', '2', '--sleep', '1200')
$m2 = [regex]::Matches($offset, 'RESULT local=([0-9\-]+ [0-9:.]+)')
Check "offset keeps the clock running" ($m2.Count -eq 2 -and $m2[0].Groups[1].Value -ne $m2[1].Groups[1].Value) $offset

# 6. child process inherits the fake time
$child = Run-Capture @('run', '--wait', '--time', '2020-05-01 12:00:00', '--', $probe, '--spawn-child')
Check "child process is injected too" ($child -match '\[child\]' -and $child -match '\|.*RESULT local=2020-05-01') $child

# 7. 32-bit target through the helper
$out86 = Run-Capture @('run', '--wait', '--time', '2020-05-01 12:00:00', '--', $probe32)
Check "x86 target via 32-bit helper" ($out86 -match 'RESULT local=2020-05-01 12:00') $out86

# 8. monitor mode: exe started in the watched directory
$testdir = Join-Path $root ('build\test-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $testdir | Out-Null
Copy-Item $probe (Join-Path $testdir 'TimeProbe.exe') -Force
Copy-Item $probe32 (Join-Path $testdir 'TimeProbe32.exe') -Force

# Warm up the freshly copied binaries (antivirus may delay the first launch).
Invoke-Probe (Join-Path $testdir 'TimeProbe.exe') --delay 50 | Out-Null
Invoke-Probe (Join-Path $testdir 'TimeProbe32.exe') --delay 50 | Out-Null

$monOut = Join-Path $env:TEMP 'timeshift_monitor_test.out'
$mon = Start-Process -FilePath $exe -ArgumentList @('--dir', "`"$testdir`"", '--time', '"2020-05-01 12:00:00"') `
    -PassThru -WindowStyle Hidden -RedirectStandardOutput $monOut -RedirectStandardError ($monOut + '.err')
Start-Sleep -Seconds 3
$watched = ''
for ($i = 0; $i -lt 3; $i++) {
    $watched = Invoke-Probe (Join-Path $testdir 'TimeProbe.exe') --delay 800 2>&1 | Out-String
    if ($watched -match 'RESULT local=2020-05-01 12:00') { break }
    Start-Sleep -Milliseconds 500
}
$watched86 = Invoke-Probe (Join-Path $testdir 'TimeProbe32.exe') --delay 800 2>&1 | Out-String
Start-Sleep -Milliseconds 300
if (-not $mon.HasExited) { Stop-Process -Id $mon.Id -Force -ErrorAction SilentlyContinue }

Check "monitor mode x64" ($watched -match 'RESULT local=2020-05-01 12:00') $watched
Check "monitor mode x86" ($watched86 -match 'RESULT local=2020-05-01 12:00') $watched86

# 8b. nested sub-folders are watched too
$nested = Join-Path $testdir 'sub\deep'
New-Item -ItemType Directory -Force -Path $nested | Out-Null
Copy-Item $probe (Join-Path $nested 'TimeProbe.exe') -Force
Invoke-Probe (Join-Path $nested 'TimeProbe.exe') --delay 50 | Out-Null
$monNested = Start-Process -FilePath $exe -ArgumentList @('--dir', "`"$testdir`"", '--time', '"2020-05-01 12:00:00"') `
    -PassThru -WindowStyle Hidden -RedirectStandardOutput (Join-Path $env:TEMP 'timeshift_nested.out')
Start-Sleep -Seconds 2
$nestedOut = Invoke-Probe (Join-Path $nested 'TimeProbe.exe') --delay 700 2>&1 | Out-String
Start-Sleep -Milliseconds 300
if (-not $monNested.HasExited) { Stop-Process -Id $monNested.Id -Force -ErrorAction SilentlyContinue }
Check "nested sub-folder is watched" ($nestedOut -match 'RESULT local=2020-05-01 12:00') $nestedOut

# 8c. watching a drive root (D:\) covers everything below it
$monRoot = Start-Process -FilePath $exe -ArgumentList @('--dir', [IO.Path]::GetPathRoot($probe), '--time', '"2020-05-01 12:00:00"') `
    -PassThru -WindowStyle Hidden -RedirectStandardOutput (Join-Path $env:TEMP 'timeshift_root.out')
Start-Sleep -Seconds 2
$rootProbeOut = Invoke-Probe $probe --delay 700 2>&1 | Out-String
Start-Sleep -Milliseconds 300
if (-not $monRoot.HasExited) { Stop-Process -Id $monRoot.Id -Force -ErrorAction SilentlyContinue }
Check "drive root is watched" ($rootProbeOut -match 'RESULT local=2020-05-01 12:00') $rootProbeOut

# 8d. delayed injection: short-lived probe is not injected, long-lived one is
$monDelay = Start-Process -FilePath $exe `
    -ArgumentList @('--dir', "`"$testdir`"", '--time', '"2020-05-01 12:00:00"', '--delay', '1500') `
    -PassThru -WindowStyle Hidden -RedirectStandardOutput (Join-Path $env:TEMP 'timeshift_delay.out')
Start-Sleep -Seconds 2
$shortOut = Invoke-Probe (Join-Path $testdir 'TimeProbe.exe') --delay 200 2>&1 | Out-String
$longOut = Invoke-Probe (Join-Path $testdir 'TimeProbe.exe') --delay 2600 2>&1 | Out-String
Start-Sleep -Milliseconds 300
if (-not $monDelay.HasExited) { Stop-Process -Id $monDelay.Id -Force -ErrorAction SilentlyContinue }
Check "delay: short-lived process not injected" ($shortOut -match ("RESULT local=" + (Get-Date).Year)) $shortOut
Check "delay: long-lived process injected" ($longOut -match 'RESULT local=2020-05-01 12:00') $longOut

# 8e. injection limit stops monitoring automatically
$monMax = Start-Process -FilePath $exe `
    -ArgumentList @('--dir', "`"$testdir`"", '--time', '"2020-05-01 12:00:00"', '--max-injections', '1') `
    -PassThru -WindowStyle Hidden -RedirectStandardOutput (Join-Path $env:TEMP 'timeshift_max.out')
Start-Sleep -Seconds 2
$firstOut = Invoke-Probe (Join-Path $testdir 'TimeProbe.exe') --delay 900 2>&1 | Out-String
Start-Sleep -Seconds 2
$stopped = $monMax.HasExited
$secondOut = Invoke-Probe (Join-Path $testdir 'TimeProbe.exe') --delay 900 2>&1 | Out-String
if (-not $monMax.HasExited) { Stop-Process -Id $monMax.Id -Force -ErrorAction SilentlyContinue }
Check "injection limit stops monitoring" `
    ($stopped -and $firstOut -match 'RESULT local=2020-05-01 12:00' -and $secondOut -match ("RESULT local=" + (Get-Date).Year)) `
    ($firstOut + $secondOut)

# 9. processes outside the directory keep the real time
$outside = Invoke-Probe $probe 2>&1 | Out-String
$year = (Get-Date).Year
Check "outside process keeps real time" ($outside -match ("RESULT local=" + $year)) $outside

# 10. GUI: start monitoring from command line, verify, then close the window
$guiExe = Join-Path $root 'bin\x64\TimeShiftGui.exe'
if (-not $SkipGui -and (Test-Path $guiExe)) {
    $guiOut = Join-Path $env:TEMP 'timeshift_gui_test.out'
    $gui = Start-Process -FilePath $guiExe `
        -ArgumentList @('--dir', "`"$testdir`"", '--time', '"2020-05-01 12:00:00"', '--start', '--no-handoff', '--delay', '0', '--max-injections', '0') `
        -PassThru -WindowStyle Hidden -RedirectStandardOutput $guiOut -RedirectStandardError ($guiOut + '.err')
    Start-Sleep -Seconds 2
    $guiProbe = Invoke-Probe (Join-Path $testdir 'TimeProbe.exe') --delay 700 2>&1 | Out-String
    Check "GUI monitoring" ($guiProbe -match 'RESULT local=2020-05-01 12:00') $guiProbe

    $gui.CloseMainWindow() | Out-Null
    Start-Sleep -Seconds 2
    $gui.Refresh()
    $guis = @($gui | Where-Object { -not $_.HasExited })
    Check "GUI closes and stops monitoring" ($guis.Count -eq 0) ''
    foreach ($p in $guis) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }

    $afterGui = Invoke-Probe (Join-Path $testdir 'TimeProbe.exe') --delay 200 2>&1 | Out-String
    Check "no monitoring after GUI closed" ($afterGui -match ("RESULT local=" + $year)) $afterGui

    # 11. GUI self-test button (needs build\tools\click.exe)
    $clickExe = Join-Path $root 'build\tools\click.exe'
    if (-not $SkipGuiSelfTest -and (Test-Path $clickExe)) {
        $guiLog = Join-Path $root 'tests_gui_self.log'
        Remove-Item $guiLog -ErrorAction SilentlyContinue
        $gui2 = Start-Process -FilePath $guiExe `
            -ArgumentList @('--dir', "`"$testdir`"", '--time', '"2020-05-01 12:00:00"', '--start', '--no-handoff', '--delay', '0', '--max-injections', '0', '--log', "`"$guiLog`"") `
            -PassThru -WindowStyle Hidden -RedirectStandardOutput (Join-Path $env:TEMP 'timeshift_gui2.out')
        Start-Sleep -Seconds 2
        & $clickExe TimeShiftGui.exe 1014 | Out-Null
        # The self-test performs two probe runs; wait for its conclusion line.
        for ($i = 0; $i -lt 30; $i++) {
            Start-Sleep -Milliseconds 500
            if (Test-Path $guiLog) {
                $probeLog = Get-Content $guiLog -Raw -Encoding UTF8 -ErrorAction SilentlyContinue
                if ($probeLog -match '\[selftest\] (PASS|PARTIAL|FAIL) ') { break }
            }
        }

        # Close first: the GUI keeps the log file open for append while running.
        $gui2.CloseMainWindow() | Out-Null
        Start-Sleep -Seconds 2
        foreach ($p in @($gui2 | Where-Object { -not $_.HasExited })) {
            Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
        }

        $selfTestLog = ''
        if (Test-Path $guiLog) {
            try {
                $fs = [System.IO.File]::Open($guiLog, 'Open', 'Read', 'ReadWrite')
                $sr = New-Object System.IO.StreamReader($fs)
                $selfTestLog = $sr.ReadToEnd()
                $sr.Close()
                $fs.Close()
            } catch { $selfTestLog = '' }
        }
        Check "GUI self-test button" ($selfTestLog -match '\[selftest\] PASS') $selfTestLog
    } else {
        Write-Host "[SKIP] GUI self-test (explicitly skipped or click.exe missing; build.ps1 -Tools enables it)" -ForegroundColor Yellow
    }
} else {
    Write-Host "[SKIP] GUI test (-SkipGui specified or TimeShiftGui.exe missing)" -ForegroundColor Yellow
}

Write-Host ""
& (Join-Path $root 'tests\exe_watch.ps1') -SkipGui:$SkipGui
Check 'exact EXE selection integration suite' ($LASTEXITCODE -eq 0) ''
Write-Host ("passed: {0}  failed: {1}" -f $passed, $failed) -ForegroundColor Cyan
if ($failed -ne 0) { exit 1 }
exit 0
