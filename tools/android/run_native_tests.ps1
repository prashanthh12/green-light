param(
    [string]$DeviceSerial = "",
    [string]$AndroidBinDir = "E:\GreenLight\builds\benchmarks\android\arm64",
    [string]$WindowsBinDir = "E:\GreenLight\builds\benchmarks",
    [string]$ResultsDir = "E:\GreenLight\builds\benchmarks\android\results",
    [string]$RemoteDir = "/data/local/tmp/greenlight",
    [switch]$SkipExpensiveBenchmarks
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
Invoke-Adb @("shell", "rm -rf $RemoteDir && mkdir -p $RemoteDir/rng_win_to_android $RemoteDir/rng_android_to_win $RemoteDir/sqlite_tmp") | Out-Null

$executables = @(
    "greenlight_benchmarks",
    "greenlight_world_tests",
    "greenlight_world_benchmark",
    "greenlight_simulation_tests",
    "greenlight_simulation_benchmark",
    "greenlight_rng_tests",
    "greenlight_sustained_tests",
    "greenlight_rng_compatibility",
    "greenlight_memory_benchmark",
    "greenlight_sqlite_tests",
    "greenlight_sqlite_benchmark",
    "greenlight_transaction_tests",
    "greenlight_transaction_benchmark",
    "greenlight_booking_tests",
    "greenlight_booking_benchmark",
    "greenlight_box_office_tests",
    "greenlight_box_office_benchmark",
    "greenlight_integration_tests",
    "greenlight_career_tests",
    "greenlight_studio_tests",
    "greenlight_release_tests",
    "greenlight_awards_tests",
    "greenlight_formats_tests",
    "greenlight_streaming_tests",
    "greenlight_ancillary_tests",
    "greenlight_franchises_tests",
    "greenlight_rereleases_tests",
    "greenlight_media_tests"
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

# Generate Windows portable SQLite benchmark DBs (MVP + Stress) for Windows -> Android verification.
$winDbPathMvp = Join-Path $ResultsDir "win_portable_mvp.db"
$winDbPathStress = Join-Path $ResultsDir "win_portable_stress.db"
$winSqliteBench = Join-Path $WindowsBinDir "greenlight_sqlite_benchmark.exe"
if (-not (Test-Path $winSqliteBench)) {
    Write-Error "ERROR: Missing Windows SQLite benchmark executable: $winSqliteBench"
    exit 1
}
& $winSqliteBench "--mode=export-db" "--scenario=mvp" "--db=$winDbPathMvp" | Out-File -FilePath (Join-Path $ResultsDir "win_sqlite_export_mvp.txt") -Encoding utf8
if ($LASTEXITCODE -ne 0) {
    Write-Error "ERROR: Windows SQLite MVP export failed."
    exit 1
}
& $winSqliteBench "--mode=export-db" "--scenario=stress" "--db=$winDbPathStress" | Out-File -FilePath (Join-Path $ResultsDir "win_sqlite_export_stress.txt") -Encoding utf8
if ($LASTEXITCODE -ne 0) {
    Write-Error "ERROR: Windows SQLite Stress export failed."
    exit 1
}
Invoke-Adb @("push", $winDbPathMvp, "$RemoteDir/sqlite_tmp/win_portable_mvp.db") | Out-Null
Invoke-Adb @("push", $winDbPathStress, "$RemoteDir/sqlite_tmp/win_portable_stress.db") | Out-Null

# Export Windows live-WAL online backup portable DB for Windows -> Android WAL backup test.
$winWalBackupPath = Join-Path $ResultsDir "win_wal_backup_portable.db"
$winTxBench = Join-Path $WindowsBinDir "greenlight_transaction_benchmark.exe"
if (-not (Test-Path $winTxBench)) {
    Write-Error "ERROR: Missing Windows transaction benchmark executable: $winTxBench"
    exit 1
}
& $winTxBench "--mode=export-wal-backup" "--db=$winWalBackupPath" | Out-File -FilePath (Join-Path $ResultsDir "win_wal_backup_export.txt") -Encoding utf8
if ($LASTEXITCODE -ne 0) {
    Write-Error "ERROR: Windows WAL backup export failed."
    exit 1
}
Invoke-Adb @("push", $winWalBackupPath, "$RemoteDir/sqlite_tmp/win_wal_backup_portable.db") | Out-Null

# 9 & 10. Execute tests, benchmarks, bidirectional RNG/SQLite checks, and memory scenarios.
$runs = @(
    @{ Name = "world_tests"; Cmd = "$RemoteDir/greenlight_world_tests" },
    @{ Name = "rng_tests"; Cmd = "$RemoteDir/greenlight_rng_tests" },
    @{ Name = "simulation_tests"; Cmd = "$RemoteDir/greenlight_simulation_tests" },
    @{ Name = "sustained_tests"; Cmd = "$RemoteDir/greenlight_sustained_tests" },
    @{ Name = "sqlite_tests"; Cmd = "$RemoteDir/greenlight_sqlite_tests --dir=$RemoteDir/sqlite_tmp/unit" },
    @{ Name = "t11_benchmarks"; Cmd = "$RemoteDir/greenlight_benchmarks" },
    @{ Name = "t12_world_benchmark"; Cmd = "$RemoteDir/greenlight_world_benchmark" },
    @{ Name = "t13_simulation_benchmark"; Cmd = "$RemoteDir/greenlight_simulation_benchmark" },
    @{ Name = "t14_sqlite_benchmark"; Cmd = "$RemoteDir/greenlight_sqlite_benchmark --dir=$RemoteDir/sqlite_tmp/bench" },
    @{ Name = "rng_win_to_android_verify"; Cmd = "$RemoteDir/greenlight_rng_compatibility --mode=verify --dir=$RemoteDir/rng_win_to_android" },
    @{ Name = "rng_android_export"; Cmd = "$RemoteDir/greenlight_rng_compatibility --mode=export --dir=$RemoteDir/rng_android_to_win" },
    @{ Name = "sqlite_win_to_android_mvp_verify"; Cmd = "$RemoteDir/greenlight_sqlite_benchmark --mode=verify-db --scenario=mvp --db=$RemoteDir/sqlite_tmp/win_portable_mvp.db" },
    @{ Name = "sqlite_win_to_android_stress_verify"; Cmd = "$RemoteDir/greenlight_sqlite_benchmark --mode=verify-db --scenario=stress --db=$RemoteDir/sqlite_tmp/win_portable_stress.db" },
    @{ Name = "sqlite_android_mvp_export"; Cmd = "$RemoteDir/greenlight_sqlite_benchmark --mode=export-db --scenario=mvp --db=$RemoteDir/sqlite_tmp/and_portable_mvp.db" },
    @{ Name = "sqlite_android_stress_export"; Cmd = "$RemoteDir/greenlight_sqlite_benchmark --mode=export-db --scenario=stress --db=$RemoteDir/sqlite_tmp/and_portable_stress.db" },
    @{ Name = "mem_mvp"; Cmd = "$RemoteDir/greenlight_memory_benchmark --scenario=mvp" },
    @{ Name = "mem_medium"; Cmd = "$RemoteDir/greenlight_memory_benchmark --scenario=medium" },
    @{ Name = "mem_stress_365"; Cmd = "$RemoteDir/greenlight_memory_benchmark --scenario=stress-365" },
    @{ Name = "mem_stress_sustained_3650"; Cmd = "$RemoteDir/greenlight_memory_benchmark --scenario=stress-sustained-3650" },
    @{ Name = "mem_growth"; Cmd = "$RemoteDir/greenlight_memory_benchmark --scenario=growth" },
    @{ Name = "mem_sqlite_mvp"; Cmd = "$RemoteDir/greenlight_sqlite_benchmark --mode=memory --scenario=mvp --dir=$RemoteDir/sqlite_tmp/mem" },
    @{ Name = "mem_sqlite_medium"; Cmd = "$RemoteDir/greenlight_sqlite_benchmark --mode=memory --scenario=medium --dir=$RemoteDir/sqlite_tmp/mem" },
    @{ Name = "mem_sqlite_stress"; Cmd = "$RemoteDir/greenlight_sqlite_benchmark --mode=memory --scenario=stress --dir=$RemoteDir/sqlite_tmp/mem" },
    @{ Name = "transaction_tests"; Cmd = "$RemoteDir/greenlight_transaction_tests --dir=$RemoteDir/sqlite_tmp/tx_unit" },
    @{ Name = "t15_concurrency"; Cmd = "$RemoteDir/greenlight_transaction_benchmark --mode=concurrency --dir=$RemoteDir/sqlite_tmp/tx_conc" },
    @{ Name = "t15_transaction_benchmark"; Cmd = "$RemoteDir/greenlight_transaction_benchmark --dir=$RemoteDir/sqlite_tmp/tx_bench" },
    @{ Name = "t15_shortlist_s2"; Cmd = "$RemoteDir/greenlight_transaction_benchmark --mode=shortlist --dir=$RemoteDir/sqlite_tmp/tx_sl2" },
    @{ Name = "t15_shortlist_s3"; Cmd = "$RemoteDir/greenlight_transaction_benchmark --mode=shortlist --dir=$RemoteDir/sqlite_tmp/tx_sl3" },
    @{ Name = "mem_transaction"; Cmd = "$RemoteDir/greenlight_transaction_benchmark --mode=memory --dir=$RemoteDir/sqlite_tmp/tx_mem" },
    @{ Name = "wal_backup_win_to_android_verify"; Cmd = "$RemoteDir/greenlight_transaction_benchmark --mode=verify-wal-backup --db=$RemoteDir/sqlite_tmp/win_wal_backup_portable.db" },
    @{ Name = "wal_backup_android_export"; Cmd = "$RemoteDir/greenlight_transaction_benchmark --mode=export-wal-backup --db=$RemoteDir/sqlite_tmp/and_wal_backup_portable.db --dir=$RemoteDir/sqlite_tmp/tx_exp" },
    @{ Name = "booking_tests"; Cmd = "$RemoteDir/greenlight_booking_tests --dir=$RemoteDir/sqlite_tmp/bk_unit" },
    @{ Name = "t16_booking_benchmark"; Cmd = "$RemoteDir/greenlight_booking_benchmark --dir=$RemoteDir/sqlite_tmp/bk_bench" },
    @{ Name = "t16_shortlist_s2"; Cmd = "$RemoteDir/greenlight_booking_benchmark --mode=shortlist --dir=$RemoteDir/sqlite_tmp/bk_sl2" },
    @{ Name = "t16_shortlist_s3"; Cmd = "$RemoteDir/greenlight_booking_benchmark --mode=shortlist --dir=$RemoteDir/sqlite_tmp/bk_sl3" },
    @{ Name = "mem_booking"; Cmd = "$RemoteDir/greenlight_booking_benchmark --mode=memory --dir=$RemoteDir/sqlite_tmp/bk_mem" },
    @{ Name = "box_office_tests"; Cmd = "$RemoteDir/greenlight_box_office_tests --dir=$RemoteDir/sqlite_tmp/bo_unit" },
    @{ Name = "integration_tests"; Cmd = "$RemoteDir/greenlight_integration_tests --dir=$RemoteDir/sqlite_tmp/int_unit" },
    @{ Name = "career_tests"; Cmd = "$RemoteDir/greenlight_career_tests" },
    @{ Name = "studio_tests"; Cmd = "$RemoteDir/greenlight_studio_tests" },
    @{ Name = "release_tests"; Cmd = "$RemoteDir/greenlight_release_tests" },
    @{ Name = "awards_tests"; Cmd = "$RemoteDir/greenlight_awards_tests" },
    @{ Name = "formats_tests"; Cmd = "$RemoteDir/greenlight_formats_tests" },
    @{ Name = "streaming_tests"; Cmd = "$RemoteDir/greenlight_streaming_tests" },
    @{ Name = "ancillary_tests"; Cmd = "$RemoteDir/greenlight_ancillary_tests" },
    @{ Name = "franchises_tests"; Cmd = "$RemoteDir/greenlight_franchises_tests" },
    @{ Name = "rereleases_tests"; Cmd = "$RemoteDir/greenlight_rereleases_tests" },
    @{ Name = "media_tests"; Cmd = "$RemoteDir/greenlight_media_tests" },
    @{ Name = "t17_box_office_benchmark"; Cmd = "$RemoteDir/greenlight_box_office_benchmark --dir=$RemoteDir/sqlite_tmp/bo_bench" },
    @{ Name = "t17_shortlist_s2"; Cmd = "$RemoteDir/greenlight_box_office_benchmark --mode=shortlist --dir=$RemoteDir/sqlite_tmp/bo_sl2" },
    @{ Name = "t17_shortlist_s3"; Cmd = "$RemoteDir/greenlight_box_office_benchmark --mode=shortlist --dir=$RemoteDir/sqlite_tmp/bo_sl3" },
    @{ Name = "mem_box_office"; Cmd = "$RemoteDir/greenlight_box_office_benchmark --mode=memory --dir=$RemoteDir/sqlite_tmp/bo_mem" }
)

if ($SkipExpensiveBenchmarks) {
    $runs = @(
        @{ Name = "world_tests"; Cmd = "$RemoteDir/greenlight_world_tests" },
        @{ Name = "rng_tests"; Cmd = "$RemoteDir/greenlight_rng_tests" },
        @{ Name = "simulation_tests"; Cmd = "$RemoteDir/greenlight_simulation_tests" },
        @{ Name = "sustained_tests"; Cmd = "$RemoteDir/greenlight_sustained_tests" },
        @{ Name = "sqlite_tests"; Cmd = "$RemoteDir/greenlight_sqlite_tests --dir=$RemoteDir/sqlite_tmp/unit" },
        @{ Name = "transaction_tests"; Cmd = "$RemoteDir/greenlight_transaction_tests --dir=$RemoteDir/sqlite_tmp/tx_unit" },
        @{ Name = "booking_tests"; Cmd = "$RemoteDir/greenlight_booking_tests --dir=$RemoteDir/sqlite_tmp/bk_unit" },
        @{ Name = "box_office_tests"; Cmd = "$RemoteDir/greenlight_box_office_tests --dir=$RemoteDir/sqlite_tmp/bo_unit" },
        @{ Name = "integration_tests"; Cmd = "$RemoteDir/greenlight_integration_tests --dir=$RemoteDir/sqlite_tmp/int_unit" },
        @{ Name = "career_tests"; Cmd = "$RemoteDir/greenlight_career_tests" },
        @{ Name = "studio_tests"; Cmd = "$RemoteDir/greenlight_studio_tests" },
        @{ Name = "release_tests"; Cmd = "$RemoteDir/greenlight_release_tests" },
        @{ Name = "awards_tests"; Cmd = "$RemoteDir/greenlight_awards_tests" },
        @{ Name = "formats_tests"; Cmd = "$RemoteDir/greenlight_formats_tests" },
        @{ Name = "streaming_tests"; Cmd = "$RemoteDir/greenlight_streaming_tests" },
        @{ Name = "ancillary_tests"; Cmd = "$RemoteDir/greenlight_ancillary_tests" },
        @{ Name = "franchises_tests"; Cmd = "$RemoteDir/greenlight_franchises_tests" },
        @{ Name = "rereleases_tests"; Cmd = "$RemoteDir/greenlight_rereleases_tests" },
        @{ Name = "media_tests"; Cmd = "$RemoteDir/greenlight_media_tests" },
        @{ Name = "t11_benchmarks"; Cmd = "$RemoteDir/greenlight_benchmarks" },
        @{ Name = "t12_world_benchmark"; Cmd = "$RemoteDir/greenlight_world_benchmark" },
        @{ Name = "t13_simulation_benchmark"; Cmd = "$RemoteDir/greenlight_simulation_benchmark" },
        @{ Name = "t16_booking_benchmark"; Cmd = "$RemoteDir/greenlight_booking_benchmark --dir=$RemoteDir/sqlite_tmp/bk_bench" },
        @{ Name = "t17_box_office_benchmark"; Cmd = "$RemoteDir/greenlight_box_office_benchmark --dir=$RemoteDir/sqlite_tmp/bo_bench" },
        @{ Name = "t17_shortlist_s2"; Cmd = "$RemoteDir/greenlight_box_office_benchmark --mode=shortlist --dir=$RemoteDir/sqlite_tmp/bo_sl2" },
        @{ Name = "t17_shortlist_s3"; Cmd = "$RemoteDir/greenlight_box_office_benchmark --mode=shortlist --dir=$RemoteDir/sqlite_tmp/bo_sl3" },
        @{ Name = "mem_box_office"; Cmd = "$RemoteDir/greenlight_box_office_benchmark --mode=memory --dir=$RemoteDir/sqlite_tmp/bo_mem" },
        @{ Name = "t16_shortlist_s2"; Cmd = "$RemoteDir/greenlight_booking_benchmark --mode=shortlist --dir=$RemoteDir/sqlite_tmp/bk_sl2" },
        @{ Name = "t16_shortlist_s3"; Cmd = "$RemoteDir/greenlight_booking_benchmark --mode=shortlist --dir=$RemoteDir/sqlite_tmp/bk_sl3" },
        @{ Name = "mem_booking"; Cmd = "$RemoteDir/greenlight_booking_benchmark --mode=memory --dir=$RemoteDir/sqlite_tmp/bk_mem" },
        @{ Name = "wal_backup_win_to_android_verify"; Cmd = "$RemoteDir/greenlight_transaction_benchmark --mode=verify-wal-backup --db=$RemoteDir/sqlite_tmp/win_wal_backup_portable.db" },
        @{ Name = "wal_backup_android_export"; Cmd = "$RemoteDir/greenlight_transaction_benchmark --mode=export-wal-backup --db=$RemoteDir/sqlite_tmp/and_wal_backup_portable.db --dir=$RemoteDir/sqlite_tmp/tx_exp" }
    )
}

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

if (-not $SkipExpensiveBenchmarks) {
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

    # Pull Android-exported SQLite benchmark DBs (MVP + Stress) and verify on Windows (Android -> Windows).
    $andDbMvpLocal = Join-Path $ResultsDir "and_portable_mvp.db"
    $andDbStressLocal = Join-Path $ResultsDir "and_portable_stress.db"
    if (Test-Path $andDbMvpLocal) { Remove-Item -Force $andDbMvpLocal }
    if (Test-Path $andDbStressLocal) { Remove-Item -Force $andDbStressLocal }
    Invoke-Adb @("pull", "$RemoteDir/sqlite_tmp/and_portable_mvp.db", $andDbMvpLocal) | Out-Null
    Invoke-Adb @("pull", "$RemoteDir/sqlite_tmp/and_portable_stress.db", $andDbStressLocal) | Out-Null

    Write-Host "Verifying Android -> Windows SQLite MVP DB compatibility on Windows..."
    $winDbVerifyMvpOut = & $winSqliteBench "--mode=verify-db" "--scenario=mvp" "--db=$andDbMvpLocal" 2>&1
    $winDbVerifyMvpExit = $LASTEXITCODE
    $winDbVerifyMvpOut | Out-File -FilePath (Join-Path $ResultsDir "sqlite_android_to_win_mvp_verify.txt") -Encoding utf8
    Write-Host "  ExitCode=$winDbVerifyMvpExit -> $(Join-Path $ResultsDir 'sqlite_android_to_win_mvp_verify.txt')"
    if ($winDbVerifyMvpExit -ne 0) {
        Write-Warning "FAILED: Android -> Windows SQLite MVP verification exited with $winDbVerifyMvpExit"
        $failures++
    }

    Write-Host "Verifying Android -> Windows SQLite Stress DB compatibility on Windows..."
    $winDbVerifyStressOut = & $winSqliteBench "--mode=verify-db" "--scenario=stress" "--db=$andDbStressLocal" 2>&1
    $winDbVerifyStressExit = $LASTEXITCODE
    $winDbVerifyStressOut | Out-File -FilePath (Join-Path $ResultsDir "sqlite_android_to_win_stress_verify.txt") -Encoding utf8
    Write-Host "  ExitCode=$winDbVerifyStressExit -> $(Join-Path $ResultsDir 'sqlite_android_to_win_stress_verify.txt')"
    if ($winDbVerifyStressExit -ne 0) {
        Write-Warning "FAILED: Android -> Windows SQLite Stress verification exited with $winDbVerifyStressExit"
        $failures++
    }
}

# Pull Android-exported WAL online backup portable DB and verify on Windows (Android -> Windows).
$andWalBackupLocal = Join-Path $ResultsDir "and_wal_backup_portable.db"
if (Test-Path $andWalBackupLocal) { Remove-Item -Force $andWalBackupLocal }
Invoke-Adb @("pull", "$RemoteDir/sqlite_tmp/and_wal_backup_portable.db", $andWalBackupLocal) | Out-Null

Write-Host "Verifying Android -> Windows WAL online backup portability on Windows..."
$winWalVerifyOut = & $winTxBench "--mode=verify-wal-backup" "--db=$andWalBackupLocal" 2>&1
$winWalVerifyExit = $LASTEXITCODE
$winWalVerifyOut | Out-File -FilePath (Join-Path $ResultsDir "wal_backup_android_to_win_verify.txt") -Encoding utf8
Write-Host "  ExitCode=$winWalVerifyExit -> $(Join-Path $ResultsDir 'wal_backup_android_to_win_verify.txt')"
if ($winWalVerifyExit -ne 0) {
    Write-Warning "FAILED: Android -> Windows WAL backup verification exited with $winWalVerifyExit"
    $failures++
}

if ($failures -gt 0) {
    Write-Error "Android test suite finished with $failures failure(s)."
    exit 1
}

Write-Host "ALL ANDROID NATIVE TESTS AND BIDIRECTIONAL RNG CHECKS PASSED."
exit 0
