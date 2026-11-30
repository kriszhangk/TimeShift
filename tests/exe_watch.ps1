# Exact-file integration tests. Run after build.ps1, or through test.ps1.
param([switch]$SkipGui)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $root 'bin\x64\TimeShift.exe'
$gui = Join-Path $root 'bin\x64\TimeShiftGui.exe'
$work = Join-Path $root ('build\exe-test-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
$selectedDir = Join-Path $work 'selected space'
$secondDir = Join-Path $work '中文目录'
$otherDir = Join-Path $work 'excluded'
foreach ($dir in @($selectedDir, $secondDir, $otherDir)) { New-Item -ItemType Directory -Path $dir | Out-Null }
$one = Join-Path $selectedDir 'App.exe'
$two = Join-Path $secondDir 'App32.exe'
$other = Join-Path $otherDir 'App.exe'
$neighbor = Join-Path $selectedDir 'Neighbor.exe'
Copy-Item (Join-Path $root 'bin\x64\TimeProbe.exe') $one
Copy-Item (Join-Path $root 'bin\x86\TimeProbe32.exe') $two
Copy-Item $one $other
Copy-Item $one $neighbor
# Let Windows finish checking freshly copied executables before monitoring them.
foreach ($path in @($one, $two, $other, $neighbor)) {
    & $path --delay 50 | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Standalone probe failed: $path" }
}
$script:failures = 0
$script:checks = 0
$script:monitors = @()
function Assert-Result([string]$name, [bool]$ok, [string]$detail = '') {
    $script:checks++
    if ($ok) { Write-Host "[PASS] $name" -ForegroundColor Green }
    else { $script:failures++; Write-Host "[FAIL] $name`n$detail" -ForegroundColor Red }
}
function Start-Monitor([string]$program, [string[]]$options) {
    $log = Join-Path $work ([guid]::NewGuid().ToString('N') + '.log')
    $arguments = @($options) + @('--time', '"2020-05-01 12:00:00"', '--log', ('"' + $log + '"'))
    $process = Start-Process -FilePath $program -ArgumentList $arguments -PassThru -WindowStyle Hidden
    $script:monitors += $process
    for ($i = 0; $i -lt 100; $i++) {
        if (Test-Path $log) {
            $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
            try {
                $reader = New-Object IO.StreamReader($stream)
                $text = $reader.ReadToEnd()
            } finally { $stream.Dispose() }
            if ($text -match '\[ready\]') { return $process }
        }
        if ($process.HasExited) { throw "Monitor exited before ready: $log" }
        Start-Sleep -Milliseconds 100
    }
    throw "Monitor did not become ready: $log"
}
function Stop-Monitor($process) {
    if (-not $process.HasExited) { Stop-Process -Id $process.Id -Force; $process.WaitForExit() }
}
function Probe([string]$path, [string[]]$extra = @()) {
    $capture = Join-Path $work ([guid]::NewGuid().ToString('N') + '.out')
    $parameters = @((@('--delay', '1000') + $extra) | ForEach-Object { '"' + $_ + '"' })
    for ($attempt = 0; $attempt -lt 3; $attempt++) {
        try {
            $process = Start-Process -FilePath $path -ArgumentList $parameters -PassThru -WindowStyle Hidden -RedirectStandardOutput $capture
            break
        } catch {
            if ($attempt -eq 2) { throw }
            Write-Host '[INFO] Probe launch failed; retrying after a short wait'
            Start-Sleep -Milliseconds 500
        }
    }
    if (-not $process.WaitForExit(15000)) { Stop-Monitor $process; throw 'Probe timed out' }
    return Get-Content -LiteralPath $capture -Raw -Encoding UTF8
}
function Is-Fake([string]$text) { return $text -match 'RESULT local=2020-05-01 12:00' }
try {
    foreach ($bad in @((Join-Path $work 'missing.exe'), $selectedDir, (Join-Path $root 'README.md'))) {
        $text = & $exe --exe $bad --time '2020-05-01 12:00:00' 2>&1 | Out-String
        Assert-Result 'reject invalid file selection' ($LASTEXITCODE -eq 3) $text
    }
    $single = Start-Monitor $exe @('--exe', ('"' + $one + '"'), '--mode', 'freeze', '--no-children')
    $text = Probe $one @('--loop', '2', '--sleep', '100', '--spawn-child', '--child-exe', $neighbor)
    Assert-Result 'single selected EXE freezes time' (([regex]::Matches($text, '(?m)^\s*RESULT local=2020-05-01 12:00:00\.000')).Count -eq 2) $text
    Assert-Result 'no-children preserves child real time' ($text -match ('\|.*RESULT local=' + (Get-Date).Year)) $text
    $text = Probe $neighbor
    Assert-Result 'unselected EXE in same folder stays real' (-not (Is-Fake $text) -and $text -match 'RESULT local=') $text
    $text = Probe $other
    Assert-Result 'same EXE name in another folder stays real' (-not (Is-Fake $text) -and $text -match 'RESULT local=') $text
    Stop-Monitor $single

    $multi = Start-Monitor $exe @('--dir', ('"' + $work + '"'), '--exe', ('"' + $one + '"'), '--exe', ('"' + $two + '"'))
    foreach ($path in @($one, $two)) {
        $text = Probe $path
        Assert-Result 'multiple selected EXEs across folders and architectures' (Is-Fake $text) $text
    }
    $text = Probe $other
    Assert-Result '--exe overrides earlier --dir' (-not (Is-Fake $text) -and $text -match 'RESULT local=') $text
    $text = Probe $one @('--spawn-child', '--child-exe', $neighbor)
    Assert-Result 'selected EXE propagates time to child by default' ($text -match '\|.*RESULT local=2020-05-01') $text
    Stop-Monitor $multi

    $config = Join-Path $work 'files.ini'
    @"
[TimeShift]
WatchDir=$work
Exe=$one
Exe=$two
"@ | Set-Content -LiteralPath $config -Encoding UTF8
    $fromConfig = Start-Monitor $exe @('--config', ('"' + $config + '"'))
    foreach ($path in @($one, $two)) {
        $text = Probe $path
        Assert-Result 'repeated Exe configuration entries' (Is-Fake $text) $text
    }
    Stop-Monitor $fromConfig

    $override = Start-Monitor $exe @('--config', ('"' + $config + '"'), '--exe', ('"' + $other + '"'))
    $text = Probe $one
    Assert-Result 'CLI file list replaces config file list' (-not (Is-Fake $text) -and $text -match 'RESULT local=') $text
    $text = Probe $other
    Assert-Result 'CLI replacement file is monitored' (Is-Fake $text) $text
    Stop-Monitor $override

    if (-not $SkipGui) {
        $fromGui = Start-Monitor $gui @('--exe', ('"' + $one + '"'), '--exe', ('"' + $two + '"'), '--start', '--no-handoff', '--delay', '0', '--max-injections', '0')
        foreach ($path in @($one, $two)) {
            $text = Probe $path
            Assert-Result 'GUI monitors multiple EXEs' (Is-Fake $text) $text
        }
        $text = Probe $neighbor
        Assert-Result 'GUI excludes unselected neighboring EXE' (-not (Is-Fake $text) -and $text -match 'RESULT local=') $text
        $fromGui.CloseMainWindow() | Out-Null
        if (-not $fromGui.WaitForExit(5000)) { throw 'GUI did not close' }
        $settings = Get-Content (Join-Path $root 'bin\x64\TimeShiftGui.ini') -Raw -Encoding UTF8
        Assert-Result 'GUI saves file mode and both selections' ($settings -match 'FileTargets=1' -and $settings.Contains($one) -and $settings.Contains($two)) $settings
    }
} finally {
    foreach ($process in $script:monitors) { Stop-Monitor $process }
}
Write-Host "EXE selection checks: $script:checks; failures: $script:failures"
if ($script:failures) { exit 1 }
exit 0
