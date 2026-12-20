@echo off
rem VisualTV entfernen (Programmordner und Verknüpfungen; Einstellungen bleiben)
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" -Uninstall
pause
