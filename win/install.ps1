# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Patrick Baumgartner
# LG Cast for Windows – install without admin rights:
#   copies this folder to %LOCALAPPDATA%\Programs\LG Cast, adds shortcuts (Start menu, desktop) and starts the app.
#   On the first start the app offers to set up FFmpeg (download after accepting its licence).
#   -Uninstall removes the program folder and the shortcuts again (settings in %APPDATA%\lgcast stay).
param([switch]$Uninstall)
$ErrorActionPreference = 'Stop'

$app      = 'LG Cast'
$src      = Split-Path -Parent $MyInvocation.MyCommand.Path
$dest     = Join-Path $env:LOCALAPPDATA "Programs\$app"
$startDir = Join-Path ([Environment]::GetFolderPath('Programs')) $app
$desktop  = Join-Path ([Environment]::GetFolderPath('Desktop')) "$app.lnk"

# a running copy would lock its files
Get-Process lgcast-gui, lgcast-viz, lgcast -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500

if ($Uninstall) {
    Remove-Item -Recurse -Force $startDir -ErrorAction SilentlyContinue
    Remove-Item -Force $desktop -ErrorAction SilentlyContinue
    Remove-Item -Force (Join-Path ([Environment]::GetFolderPath('Startup')) "$app.lnk") -ErrorAction SilentlyContinue
    if ((Resolve-Path $src).Path -ne (Resolve-Path $dest -ErrorAction SilentlyContinue).Path) {
        Remove-Item -Recurse -Force $dest -ErrorAction SilentlyContinue
        Write-Host "$app wurde entfernt. (Einstellungen: %APPDATA%\lgcast, FFmpeg: %LOCALAPPDATA%\lgcast\ffmpeg)"
    } else {
        # running from the installed folder: remove it once this script has ended
        Start-Process cmd -ArgumentList "/c timeout /t 2 >nul & rmdir /s /q `"$dest`"" -WindowStyle Hidden
        Write-Host "$app wird entfernt."
    }
    exit 0
}

if (-not (Test-Path (Join-Path $src 'lgcast-gui.exe'))) { throw "lgcast-gui.exe nicht gefunden – bitte das ZIP vollständig entpacken." }

if ((Resolve-Path $src).Path -ne (Join-Path $env:LOCALAPPDATA "Programs\$app")) {
    Write-Host "Kopiere $app nach $dest …"
    if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }   # old version: replaced as a whole
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    Copy-Item -Path (Join-Path $src '*') -Destination $dest -Recurse -Force
}

$shell = New-Object -ComObject WScript.Shell
function New-Link($path, $target, $arguments, $desc) {
    $l = $shell.CreateShortcut($path)
    $l.TargetPath = $target
    $l.Arguments = $arguments
    $l.WorkingDirectory = $dest
    $l.IconLocation = "$target,0"
    $l.Description = $desc
    $l.Save()
}
New-Item -ItemType Directory -Force -Path $startDir | Out-Null
$exe = Join-Path $dest 'lgcast-gui.exe'
New-Link (Join-Path $startDir "$app.lnk") $exe '' 'Fotos, Videos, Musik und Bildschirm auf den Fernseher'
New-Link (Join-Path $startDir "$app deinstallieren.lnk") (Join-Path $dest 'deinstallieren.cmd') '' "$app entfernen"
New-Link $desktop $exe '' 'Fotos, Videos, Musik und Bildschirm auf den Fernseher'

Write-Host "$app ist installiert (Startmenü und Desktop). Die App startet jetzt."
Start-Process $exe
