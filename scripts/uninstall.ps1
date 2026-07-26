<#
.SYNOPSIS
    Remove occam: stop it, unregister the task, delete the binary.

.DESCRIPTION
    Requires an elevated prompt, since it touches Program Files and the task
    store.

    Config and per-user state are kept by default. Removing settings someone
    hand-edited is not something an uninstaller should do without being asked --
    pass -Purge if that is genuinely what you want.

.PARAMETER Purge
    Also delete %PROGRAMDATA%\occam (config) and %APPDATA%\occam (saved profile).
#>
[CmdletBinding()]
param(
    [switch]$Purge
)

$ErrorActionPreference = 'Stop'

$identity = [Security.Principal.WindowsPrincipal]::new(
    [Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $identity.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw "Run this from an elevated prompt."
}

$taskName   = 'occam'
$installDir = Join-Path $env:ProgramFiles 'occam'
$configDir  = Join-Path $env:ProgramData 'occam'
$stateDir   = Join-Path $env:AppData 'occam'

if (Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue) {
    Write-Host "stopping and unregistering the task"
    Stop-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue
    Unregister-ScheduledTask -TaskName $taskName -Confirm:$false
} else {
    Write-Host "no scheduled task registered"
}

Get-Process occam -ErrorAction SilentlyContinue | ForEach-Object {
    Write-Host "  stopping pid $($_.Id)"
    $_ | Stop-Process -Force
}
Start-Sleep -Milliseconds 700

if (Test-Path $installDir) {
    Remove-Item $installDir -Recurse -Force
    Write-Host "removed $installDir"
}

foreach ($dir in @($configDir, $stateDir)) {
    if (-not (Test-Path $dir)) { continue }
    if ($Purge) {
        Remove-Item $dir -Recurse -Force
        Write-Host "removed $dir"
    } else {
        Write-Host "kept $dir  (pass -Purge to remove)"
    }
}

Write-Host ""
Write-Host "Done. Note occam never modified the devices' stored settings, so the"
Write-Host "keyboard and mouse keep whatever they had; they will fall back to"
Write-Host "their own hardware effects. OpenRGB is a separate install and is"
Write-Host "untouched."
