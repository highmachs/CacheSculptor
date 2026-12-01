$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Push-Location $Root
try {
    cmake -S . --preset windows-clang23-release
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    cmake --build --preset windows-clang23-release
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    ctest --test-dir build/windows-clang23-release --output-on-failure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    & "build/windows-clang23-release/sculpt.exe" doctor --json "build/windows-clang23-release/doctor.json"
    Write-Host "Suite completed. Doctor report at build/windows-clang23-release/doctor.json"
} finally {
    Pop-Location
}
