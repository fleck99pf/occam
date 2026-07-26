<#
.SYNOPSIS
    Install occam: copy the binary, seed a config, and register a logon task.

.DESCRIPTION
    Requires an elevated prompt. The Scheduled Task runs with highest privileges,
    which is not decoration: restarting the OpenRGB service after a KVM switch or
    a resume needs it, and a task grants it at logon with no UAC prompt.

    The binary is copied to Program Files rather than run from the build tree on
    purpose. Pointing the task at build output means a rebuild silently changes
    what runs at logon, and a failed build can leave nothing to run at all.

.PARAMETER Configuration
    Build configuration to install from. Defaults to Release.

.PARAMETER NoStart
    Register the task but do not start it now.
#>
[CmdletBinding()]
param(
    [ValidateSet('Release', 'RelWithDebInfo', 'Debug')]
    [string]$Configuration = 'Release',
    [switch]$NoStart
)

$ErrorActionPreference = 'Stop'

$identity = [Security.Principal.WindowsPrincipal]::new(
    [Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $identity.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw "Run this from an elevated prompt: the task needs highest privileges so it can restart the OpenRGB service."
}

$repo      = Split-Path -Parent $PSScriptRoot
$source    = Join-Path $repo "build\msvc-x64\bin\$Configuration\occam.exe"
$installDir = Join-Path $env:ProgramFiles 'occam'
$configDir = Join-Path $env:ProgramData 'occam'
$target    = Join-Path $installDir 'occam.exe'
$taskName  = 'occam'

if (-not (Test-Path $source)) {
    throw "Build first: scripts\build.cmd $Configuration  (missing $source)"
}

Write-Host "installing from $source"

# Stop a running instance, or the copy fails on a locked file.
Get-Process occam -ErrorAction SilentlyContinue | ForEach-Object {
    Write-Host "  stopping running instance (pid $($_.Id))"
    $_ | Stop-Process -Force
}
if (Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue) {
    Write-Host "  removing the existing task"
    Unregister-ScheduledTask -TaskName $taskName -Confirm:$false
}
Start-Sleep -Milliseconds 700

New-Item -ItemType Directory -Force -Path $installDir | Out-Null
New-Item -ItemType Directory -Force -Path $configDir | Out-Null
Copy-Item $source $target -Force
Write-Host "  binary  -> $target"

# Seed a config only if absent: never overwrite one that has been hand-edited.
$configFile = Join-Path $configDir 'config.json'
if (Test-Path $configFile) {
    Write-Host "  config  -> $configFile (kept existing)"
} else {
    @'
{
    "tick_hz": 60,
    "brightness": 1.0,
    "openrgb": { "host": "127.0.0.1", "port": 6742 },
    "devices": {
        "ornata_v2":     { "ambient": true, "reactive": true  },
        "basilisk_v3":   { "ambient": true, "reactive": false },
        "leviathan_pro": { "ambient": true, "reactive": true  }
    }
}
'@ | Set-Content -Path $configFile -Encoding utf8
    Write-Host "  config  -> $configFile (seeded)"
}

# At logon, elevated, and restarted a few times on failure -- the lightweight
# substitute for the crash recovery a real service would give for free.
$action    = New-ScheduledTaskAction -Execute $target
$trigger   = New-ScheduledTaskTrigger -AtLogOn -User $env:USERNAME
$principal = New-ScheduledTaskPrincipal -UserId "$env:USERDOMAIN\$env:USERNAME" `
                                        -LogonType Interactive `
                                        -RunLevel Highest
$settings  = New-ScheduledTaskSettingsSet `
                -AllowStartIfOnBatteries `
                -DontStopIfGoingOnBatteries `
                -RestartCount 3 `
                -RestartInterval (New-TimeSpan -Minutes 1) `
                -ExecutionTimeLimit ([TimeSpan]::Zero) `
                -MultipleInstances IgnoreNew

Register-ScheduledTask -TaskName $taskName -Action $action -Trigger $trigger `
                       -Principal $principal -Settings $settings `
                       -Description 'occam RGB lighting controller' | Out-Null
Write-Host "  task    -> '$taskName' at logon, highest privileges"

if (-not $NoStart) {
    Start-ScheduledTask -TaskName $taskName
    Start-Sleep -Seconds 3
    $running = Get-Process occam -ErrorAction SilentlyContinue
    if ($running) {
        Write-Host "  started (pid $($running.Id))"
    } else {
        Write-Warning "task started but no occam process is running; check Task Scheduler history"
    }
}

Write-Host ""
Write-Host "Done. Manage it with:"
Write-Host "    schtasks /end   /tn occam     # stop"
Write-Host "    schtasks /run   /tn occam     # start"
Write-Host "    scripts\uninstall.ps1         # remove"
