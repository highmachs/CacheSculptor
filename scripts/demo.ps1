$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Push-Location $Root
try {
    $sculpt = 'build/windows-clang23-release/sculpt.exe'
    $demoDir = 'runs/demo'
    if (Test-Path $demoDir) { Remove-Item -Recurse -Force $demoDir }

    Write-Host "=== 1. Hardware & Toolchain Check (sculpt doctor) ==="
    & $sculpt doctor
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "=== 2. Software Trace Collection (sculpt profile) ==="
    & $sculpt profile --target build/windows-clang23-trace/fs_adjacent.exe --out $demoDir -- --warmup 10000 --ops 250000 --cpus 0,2
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "=== 3. AST + PDB Field Attribution & Trace Export (sculpt analyze) ==="
    & $sculpt analyze --run $demoDir --sarif "$demoDir/findings.sarif" --chrome-trace "$demoDir/chrome_trace.json"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Get-Content "$demoDir/findings.json"

    Write-Host "=== 4. Deterministic Rewrite Preview (sculpt optimize --dry-run) ==="
    & $sculpt optimize --run $demoDir --finding 1 --dry-run
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "Demo complete. Inspect $demoDir/chrome_trace.json in https://ui.perfetto.dev"
} finally {
    Pop-Location
}
