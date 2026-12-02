# Optional Administrator setup for PRD OS-level sandbox hardening:
#   1. Creates standard low-privilege user `sculptrun`
#   2. Blocks outbound network traffic for candidate executables in wt\slot*
# Run from an elevated PowerShell prompt.

$ErrorActionPreference = 'Stop'
$isAdmin = ([Security.Principal.WindowsPrincipal] [Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Write-Error "Run this script from an elevated Administrator PowerShell."
    exit 1
}

if (-not (Get-LocalUser -Name 'sculptrun' -ErrorAction SilentlyContinue)) {
    $pw = ConvertTo-SecureString ([Guid]::NewGuid().ToString() + "!Aa1") -AsPlainText -Force
    New-LocalUser -Name 'sculptrun' -Password $pw -Description 'CacheSculptor low-privilege benchmark runner' -PasswordNeverExpires | Out-Null
    Write-Host "Created local standard user 'sculptrun'."
} else {
    Write-Host "User 'sculptrun' already exists."
}

$Root = Split-Path -Parent $PSScriptRoot
$slotExePattern = Join-Path $Root 'wt\slot0\build\windows-clang23-release\*.exe'
if (-not (Get-NetFirewallRule -DisplayName 'CacheSculptor-Block-Slot-Outbound' -ErrorAction SilentlyContinue)) {
    New-NetFirewallRule -DisplayName 'CacheSculptor-Block-Slot-Outbound' `
        -Direction Outbound -Action Block -Program $slotExePattern -Enabled True | Out-Null
    Write-Host "Added Windows Firewall outbound block for $slotExePattern."
}
