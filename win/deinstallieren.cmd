@echo off
rem LG Cast entfernen (Programmordner und Verknüpfungen; Einstellungen bleiben)
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" -Uninstall
pause
