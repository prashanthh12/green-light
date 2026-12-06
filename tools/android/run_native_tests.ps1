param(
    [string]$DeviceSerial = "",
    [string]$AndroidBinDir = "E:\GreenLight\builds\benchmarks\android\arm64",
    [string]$WindowsBinDir = "E:\GreenLight\builds\benchmarks",
    [string]$ResultsDir = "E:\GreenLight\builds\benchmarks\android\results",
    [string]$RemoteDir = "/data/local/tmp/greenlight"
)

$ErrorActionPreference = "Stop"

# 1. Locate ADB from configured Android SDK.
$sdkCandidates = @($env:ANDROID_HOME, $env:ANDROID_SDK_ROOT, "C:\Android\Sdk") | Where-Object { $_ -and $_.Trim() -ne "" }
$adbPath = $null
foreach ($sdk in $sdkCandidates) {
    $candidate = Join-Path $sdk "platform-tools\adb.exe"
    if (Test-Path $candidate) {
        $adbPath = $candidate
        break
    }
}
if (-not $adbPath) {
    $cmd = Get-Command adb -ErrorAction SilentlyContinue
    if ($cmd) { $adbPath = $cmd.Source }
}
if (-not $adbPath) {
    Write-Error "ERROR: Could not locate adb.exe. Set ANDROID_HOME or ANDROID_SDK_ROOT."
    exit 1
}

# 2. Detect connected Android devices.
$rawDevices = & $adbPath devices
$onlineDevices = @()
foreach ($line in $rawDevices) {
    if ($line -match "^([^\s]+)\s+device$") {
        $onlineDevices += $Matches[1]
    }
}

if ($onlineDevices.Count -eq 0) {
    Write-Error "ERROR: No online Android devices detected via ADB."
    exit 1
}

# 3. Require explicit selection when multiple devices are connected.
if ($onlineDevices.Count -gt 1) {
    if (-not $DeviceSerial) {
        Write-Error ("ERROR: Multiple Android devices detected (" + ($onlineDevices -join ", ") + "). Pass -DeviceSerial <serial>.")
        exit 1
    }
    if ($onlineDevices -notcontains $DeviceSerial) {
        Write-Error "ERROR: Device '$DeviceSerial' is not in online device list."
        exit 1
    }
} else {
    if (-not $DeviceSerial) {
        $DeviceSerial = $onlineDevices[0]
    } elseif ($onlineDevices[0] -ne $DeviceSerial) {
        Write-Error "ERROR: Requested device '$DeviceSerial' not found."
        exit 1
    }
}

function Invoke-Adb {
    param([string[]]$AdbArgs)
    & $adbPath -s $DeviceSerial @AdbArgs
}

function Invoke-AdbShellChecked {
    param([string]$ShellCommand, [string]$OutFile)
    $wrapped = "$ShellCommand; echo __GREENLIGHT_EXIT__=`$?"
    $output = Invoke-Adb @("shell", $wrapped)
    $exitCode = -1
    $cleanLines = @()
    foreach ($ln in $output) {
        if ($ln -match "^__GREENLIGHT_EXIT__=(-?\d+)$") {
            $exitCode = [int]$Matches[1]
        } else {
            $cleanLines += $ln
        }
    }
    if ($OutFile) {
        $cleanLines | Out-File -FilePath $OutFile -Encoding utf8
    }
    return [PSCustomObject]@{
        ExitCode = $exitCode
        Output = ($cleanLines -join "`n")
    }
}

New-Item -ItemType Directory -Force -Path $ResultsDir | Out-Null

# 4. Verify ARM64 support.
$abiList = (Invoke-Adb @("shell", "getprop ro.product.cpu.abilist") | Out-String).Trim()
if ($abiList -notmatch "arm64-v8a") {
    Write-Error "ERROR: Device '$DeviceSerial' does not report arm64-v8a support (abilist='$abiList')."
    exit 1
}

# 5. Record device specifications.
$specs = @(
    "DeviceSerial: $DeviceSerial",
    "Model: $((Invoke-Adb @('shell', 'getprop ro.product.model') | Out-String).Trim())",
    "Manufacturer: $((Invoke-Adb @('shell', 'getprop ro.product.manufacturer') | Out-String).Trim())",
    "AndroidVersion: $((Invoke-Adb @('shell', 'getprop ro.build.version.release') | Out-String).Trim())",
    "SdkLevel: $((Invoke-Adb @('shell', 'getprop ro.build.version.sdk') | Out-String).Trim())",
    "AbiList: $abiList",
    "Kernel: $((Invoke-Adb @('shell', 'uname -a') | Out-String).Trim())"
)
$specs += "--- /proc/meminfo (head) ---"
$specs += (Invoke-Adb @("shell", "head -n 5 /proc/meminfo"))
$specs | Out-File -FilePath (Join-Path $ResultsDir "device_specs.txt") -Encoding utf8

Write-Host "Using ADB: $adbPath | Device: $DeviceSerial | ABIs: $abiList"

# 6. Prepare isolated remote directory.
Invoke-Adb @("shell", "rm -rf $RemoteDir && mkdir -p $RemoteDir/rng_win_to_android $RemoteDir/rng_android_to_win") | Out-Null

$executables = @(
    "greenlight_benchmarks",
    "greenlight_world_tests",
    "greenlight_world_benchmark",
    "greenlight_simulation_tests",
    "greenlight_simulation_benchmark",
    "greenlight_rng_tests",
    "greenlight_sustained_tests",
    "greenlight_rng_compatibility",
    "greenlight_memory_benchmark"
)

# 7 & 8. Transfer executables and set permissions.
foreach ($exe in $executables) {
    $localPath = Join-Path $AndroidBinDir $exe
    if (-not (Test-Path $localPath)) {
        Write-Error "ERROR: Missing Android executable: $localPath"
        exit 1
    }
    Invoke-Adb @("push", $localPath, "$RemoteDir/$exe") | Out-Null
    Invoke-Adb @("shell", "chmod 755 $RemoteDir/$exe") | Out-Null
}

# Generate Windows RNG export vectors for Windows -> Android test.
$winExportDir = Join-Path $ResultsDir "rng_win_to_android"
New-Item -ItemType Directory -Force -Path $winExportDir | Out-Null
$winCompatExe = Join-Path $WindowsBinDir "greenlight_rng_compatibility.exe"
if (-not (Test-Path $winCompatExe)) {
    Write-Error "ERROR: Missing Windows compatibility executable: $winCompatExe"
    exit 1
}
& $winCompatExe "--mode=export" "--dir=$winExportDir" | Out-File -FilePath (Join-Path $ResultsDir "win_rng_export.txt") -Encoding utf8
if ($LASTEXITCODE -ne 0) {
    Write-Error "ERROR: Windows RNG export failed."
    exit 1
}
Invoke-Adb @("push", "$winExportDir/.", "$RemoteDir/rng_win_to_android/") | Out-Null

# 9 & 10. Execute tests, benchmarks, bidirectional RNG checks, and memory scenarios.
$runs = @(
    @{ Name = "world_tests"; Cmd = "$RemoteDir/greenlight_world_tests" },
    @{ Name = "rng_tests"; Cmd = "$RemoteDir/greenlight_rng_tests" },
    @{ Name = "simulation_tests"; Cmd = "$RemoteDir/greenlight_simulation_tests" },
    @{ Name = "sustained_tests"; Cmd = "$RemoteDir/greenlight_sustained_tests" },
    @{ Name = "t11_benchmarks"; Cmd = "$RemoteDir/greenlight_benchmarks" },
    @{ Name = "t12_world_benchmark"; Cmd = "$RemoteDir/greenlight_world_benchmark" },
    @{ Name = "t13_simulation_benchmark"; Cmd = "$RemoteDir/greenlight_simulation_benchmark" },
    @{ Name = "rng_win_to_android_verify"; Cmd = "$RemoteDir/greenlight_rng_compatibility --mode=verify --dir=$RemoteDir/rng_win_to_android" },
    @{ Name = "rng_android_export"; Cmd = "$RemoteDir/greenlight_rng_compatibility --mode=export --dir=$RemoteDir/rng_android_to_win" },
    @{ Name = "mem_mvp"; Cmd = "$RemoteDir/greenlight_memory_benchmark --scenario=mvp" },
    @{ Name = "mem_medium"; Cmd = "$RemoteDir/greenlight_memory_benchmark --scenario=medium" },
    @{ Name = "mem_stress_365"; Cmd = "$RemoteDir/greenlight_memory_benchmark --scenario=stress-365" },
    @{ Name = "mem_stress_sustained_3650"; Cmd = "$RemoteDir/greenlight_memory_benchmark --scenario=stress-sustained-3650" },
    @{ Name = "mem_growth"; Cmd = "$RemoteDir/greenlight_memory_benchmark --scenario=growth" }
)

$failures = 0
foreach ($r in $runs) {
    $logFile = Join-Path $ResultsDir ($r.Name + ".txt")
    Write-Host "Running $($r.Name) on Android..."
    $res = Invoke-AdbShellChecked -ShellCommand $r.Cmd -OutFile $logFile
    Write-Host "  ExitCode=$($res.ExitCode) -> $logFile"
    if ($res.ExitCode -ne 0) {
        Write-Warning "FAILED: $($r.Name) exited with $($res.ExitCode)"
        $failures++
    }
}

# Pull Android-exported RNG vectors and verify on Windows (Android -> Windows).
$androidExportLocal = Join-Path $ResultsDir "rng_android_to_win"
if (Test-Path $androidExportLocal) { Remove-Item -Recurse -Force $androidExportLocal }
Invoke-Adb @("pull", "$RemoteDir/rng_android_to_win", $ResultsDir) | Out-Null

Write-Host "Verifying Android -> Windows RNG compatibility on Windows..."
$winVerifyOut = & $winCompatExe "--mode=verify" "--dir=$androidExportLocal" 2>&1
$winVerifyExit = $LASTEXITCODE
$winVerifyOut | Out-File -FilePath (Join-Path $ResultsDir "rng_android_to_win_verify.txt") -Encoding utf8
Write-Host "  ExitCode=$winVerifyExit -> $(Join-Path $ResultsDir 'rng_android_to_win_verify.txt')"
if ($winVerifyExit -ne 0) {
    Write-Warning "FAILED: Android -> Windows RNG verification exited with $winVerifyExit"
    $failures++
}

if ($failures -gt 0) {
    Write-Error "Android test suite finished with $failures failure(s)."
    exit 1
}

Write-Host "ALL ANDROID NATIVE TESTS AND BIDIRECTIONAL RNG CHECKS PASSED."
exit 0
