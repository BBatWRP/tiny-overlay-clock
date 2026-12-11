@echo off
setlocal
REM Signs one file with the EdgeClock code-signing key (Authenticode, SHA-256,
REM RFC 3161 timestamp). Used by build.bat and by Inno Setup for the setup and
REM uninstaller. The key lives only in this user's certificate store; without
REM it the file is left unsigned and the build still succeeds.
REM The updater (kUpdSigners in EdgeClock.cpp) only runs installers signed by
REM this certificate: see CLAUDE.md before changing it.
set "THUMB=70B5BE0100C5C4B1057C06D3CD40EB64AE04743B"
if not defined SIGNTOOL set "SIGNTOOL=C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
if not exist "%SIGNTOOL%" (
    echo sign.bat: signtool not found, %~nx1 left unsigned.
    exit /b 0
)
powershell -NoProfile -Command "if (Test-Path Cert:\CurrentUser\My\%THUMB%) { exit 0 } else { exit 1 }"
if errorlevel 1 (
    echo sign.bat: signing key not in this user's store, %~nx1 left unsigned.
    exit /b 0
)
"%SIGNTOOL%" sign /q /sha1 %THUMB% /s My /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 "%~1"
if errorlevel 1 (
    echo sign.bat: signing %~nx1 failed.
    exit /b 1
)
echo Signed %~nx1
