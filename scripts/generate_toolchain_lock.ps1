$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$tools = @('clang-cl', 'clang++', 'lld-link', 'llvm-pdbutil', 'llvm-dwarfdump', 'sccache', 'cmake', 'ninja', 'python', 'uv', 'git')
$entries = @()
foreach ($name in $tools) {
    $cmd = Get-Command $name -ErrorAction SilentlyContinue
    if ($cmd) {
        $p = $cmd.Source.Replace('\', '/')
        $p = $p.Replace($env:USERPROFILE.Replace('\', '/'), '${USERPROFILE}')
        $p = $p.Replace($env:LOCALAPPDATA.Replace('\', '/'), '${LOCALAPPDATA}')
        $hash = (Get-FileHash -Algorithm SHA256 $cmd.Source).Hash.ToLower()
        $ver = (& $cmd.Source --version 2>$null | Select-Object -First 1)
        $entries += [ordered]@{ name = $name; version = "$ver"; path = $p; sha256 = $hash }
    }
}
$obj = [ordered]@{
    schema_version = 1
    tools = $entries
    model = [ordered]@{ file = 'Qwen3.5-4B-Q4_K_M.gguf'; sha256 = $null }
}
$obj | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $Root 'toolchain.lock.json') -Encoding utf8
Write-Host "Updated toolchain.lock.json with $($entries.Count) tools."
