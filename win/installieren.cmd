@echo off
rem VisualTV installieren (ohne Administratorrechte): Startmenü, Desktop, danach FFmpeg-Einrichtung in der App
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1"
if errorlevel 1 pause
