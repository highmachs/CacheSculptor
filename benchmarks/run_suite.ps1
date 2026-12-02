$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Push-Location $Root
try {
    # Load VsDevCmd first if INCLUDE is not yet set
    if (-not $env:INCLUDE) {
        $vsdev = 'C:\Program Files\Microsoft Visual Studio\2026\BuildTools\Common7\Tools\VsDevCmd.bat'
        if (Test-Path $vsdev) {
            $envDump = cmd /c "`"$vsdev`" -arch=amd64 -host_arch=amd64 >nul && set"
            foreach ($line in $envDump) {
                if ($line -match '^([^=]+)=(.*)$') {
                    [System.Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process')
                }
            }
        }
    }

    # Prepend LLVM 23.1.7, ASan runtime, and sccache AFTER VsDevCmd so LLVM's clang_rt.asan_dynamic-x86_64.dll wins
    $extraPaths = @(
        "$env:USERPROFILE\.local\llvm\bin",
        "$env:USERPROFILE\.local\llvm\lib\clang\23\lib\windows",
        "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Mozilla.sccache_Microsoft.Winget.Source_8wekyb3d8bbwe\sccache-v0.20.1-x86_64-pc-windows-msvc",
        "$env:LOCALAPPDATA\Microsoft\WinGet\Links"
    )
    foreach ($p in $extraPaths) {
        if ((Test-Path $p) -and ($env:PATH -notlike "$p*")) {
            $env:PATH = "$p;$env:PATH"
        }
    }

    $suiteDir = Join-Path $Root 'runs/suite'
    if (Test-Path $suiteDir) { Remove-Item -Recurse -Force $suiteDir }
    New-Item -ItemType Directory -Force -Path $suiteDir | Out-Null

    Write-Host "=== 1. Configure & Build (release, trace, asan) ==="
    foreach ($preset in @('windows-clang23-release', 'windows-clang23-trace', 'windows-clang23-asan')) {
        cmake -S . --preset $preset
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        cmake --build --preset $preset
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    Write-Host "=== 2. CTest (release + asan) ==="
    ctest --test-dir build/windows-clang23-release --output-on-failure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    ctest --test-dir build/windows-clang23-asan --output-on-failure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $sculpt = 'build/windows-clang23-release/sculpt.exe'

    Write-Host "=== 3. sculpt doctor ==="
    & $sculpt doctor --json "$suiteDir/doctor.json"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "=== 4. sculpt profile + analyze (fixtures) ==="
    & $sculpt profile --target build/windows-clang23-trace/fs_adjacent.exe --out "$suiteDir/fs_adjacent" -- --warmup 10000 --ops 100000
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $sculpt analyze --run "$suiteDir/fs_adjacent" --sarif "$suiteDir/fs_adjacent/findings.sarif"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    & $sculpt profile --target build/windows-clang23-trace/hot_cold_bench.exe --out "$suiteDir/hot_cold" -- --warmup 1000 --ops 10000
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $sculpt analyze --run "$suiteDir/hot_cold" --target fixtures/hot_cold/sculpt.target.json
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    & $sculpt profile --target build/windows-clang23-trace/aos_soa_bench.exe --out "$suiteDir/aos_soa" -- --warmup 1000 --ops 20000
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $sculpt analyze --run "$suiteDir/aos_soa" --target fixtures/aos_soa/sculpt.target.json
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "=== 5. sculpt compare (30 pairs, 10M ops, 2s pause) ==="
    & $sculpt compare --baseline build/windows-clang23-release/fs_adjacent.exe --candidate build/windows-clang23-release/fs_adjacent_padded.exe --pairs 30 --ops 10000000 --pause-ms 2000 --false-sharing --out "$suiteDir/evidence_fs_adjacent.json"
    Write-Host "fs_adjacent compare exit code: $LASTEXITCODE"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if (Test-Path 'build/windows-clang23-release/spsc_queue_bench.exe') {
        Write-Host "=== 6. rigtorp/SPSCQueue benchmark ==="
        $spscOut = & build/windows-clang23-release/spsc_queue_bench.exe --warmup 100000 --ops 5000000 --cpus 0,2
        $spscOut | Out-File -FilePath "$suiteDir/spsc_queue.json" -Encoding utf8
        Write-Host $spscOut
    }

    Write-Host "=== 7. sculpt assert (layout.lock.json check) ==="
    $lockJson = '{"schema_version":1,"line_size":64,"structs":[{"name":"Counters","size":16,"align":8,"fields":[{"name":"bid_updates","offset":0,"size":8,"line":0},{"name":"ask_updates","offset":8,"size":8,"line":0}],"shared_lines":[0]}]}'
    $lockJson | Out-File -FilePath "$suiteDir/layout.lock.json" -Encoding ascii
    & $sculpt assert --run "$suiteDir/fs_adjacent" --lock "$suiteDir/layout.lock.json" --target fixtures/false_sharing/sculpt.target.json
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "Suite completed cleanly. Artifacts in $suiteDir"
} finally {
    Pop-Location
}
