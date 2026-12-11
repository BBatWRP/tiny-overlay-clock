@echo off
setlocal
REM Release build: exe (signed), then the signed installer in Output\.
REM Pass --no-pause to run it unattended.
set "NOPAUSE="
if /i "%~1"=="--no-pause" set "NOPAUSE=1"
call "%~dp0build.bat" --no-pause || goto :fail
set "ISCC=iscc"
where iscc >nul 2>nul || set "ISCC=%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
cd /d "%~dp0"
"%ISCC%" /Q /DSign "/Sedgesign=cmd /c $q$q%~dp0sign.bat$q $f$q" EdgeClock.iss || goto :fail
echo Installer built in Output\
if not defined NOPAUSE pause
exit /b 0
:fail
echo Packaging failed!
if not defined NOPAUSE pause
exit /b 1
