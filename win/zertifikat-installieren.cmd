@echo off
rem VisualTV: das Codesignatur-Zertifikat von BlackPro auf diesem PC als vertrauenswuerdig eintragen.
rem Danach erkennt Windows die VisualTV-Programme als "Herausgeber: Patrick Baumgartner (BlackPro)".
rem Entfernen: certmgr.msc -> "Vertrauenswuerdige Stammzertifizierungsstellen" und "Vertrauenswuerdige Herausgeber".
chcp 65001 >nul
net session >nul 2>&1
if errorlevel 1 (
    echo Administratorrechte werden gebraucht - Windows fragt gleich nach.
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)
set "CER=%~dp0BlackPro-Codesignatur.cer"
echo Zertifikat: %CER%
certutil -addstore -f Root "%CER%" >nul && echo   OK: Vertrauenswuerdige Stammzertifizierungsstellen
certutil -addstore -f TrustedPublisher "%CER%" >nul && echo   OK: Vertrauenswuerdige Herausgeber
echo.
echo Fertig. VisualTV kann jetzt gestartet werden (visualtv-gui.exe).
pause
