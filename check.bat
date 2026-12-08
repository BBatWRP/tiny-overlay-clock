@echo off
REM ============================================================
REM  EdgeClock static checks - free, deterministic, no network.
REM  Run this before tagging a release. Everything it reports is
REM  produced by the compiler, so there are no false "opinions".
REM  Pass --no-pause to run it unattended (CI, scripts).
REM ============================================================
setlocal
set "NOPAUSE="
if /i "%~1"=="--no-pause" set "NOPAUSE=1"

echo.
echo [1/4] Full warning set (-Wall -Wextra)
echo ------------------------------------------------------------
g++ -fsyntax-only EdgeClock.cpp ^
    -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
if %errorlevel% neq 0 goto :failed

echo.
echo [2/4] Stricter pass (shadowing, format strings, null derefs)
echo ------------------------------------------------------------
REM -O2 is required for -Wnull-dereference to see through the data flow.
g++ -c EdgeClock.cpp -o nul -O2 ^
    -Wshadow -Wformat=2 -Wnull-dereference -Wcast-align ^
    -Wno-unused-parameter -Wno-missing-field-initializers
if %errorlevel% neq 0 goto :failed

echo.
echo [3/4] GDI/handle pairing audit
echo ------------------------------------------------------------
echo   Each create must have a matching release. Investigate any
echo   pair whose counts do not line up.
echo.
call :count "GetDC("               "ReleaseDC("
call :count "CreateCompatibleDC("  "DeleteDC("
call :count "CreatePopupMenu("     "DestroyMenu("
echo.
echo   (CreatePopupMenu may legitimately exceed DestroyMenu:
echo    DestroyMenu is recursive and frees attached submenus.)

echo.
echo   printf engine: libstdc++ forces __USE_MINGW_ANSI_STDIO=1, so any
echo   fprintf / swprintf / _stprintf call links MinGW's own formatter
echo   (~36 KB, a third of the exe). Use FormatTo / _snprintf instead.
echo   (Same flags as build.bat: without --gc-sections the unused inline
echo    wrappers stay linked and this would always fail.)
g++ EdgeClock.cpp -o "%TEMP%\ec_symcheck.exe" -Os -mwindows ^
    -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -Wl,--gc-sections ^
    -lgdi32 -luser32 -lgdiplus -lcomdlg32 -lole32 -luuid -ldwmapi -lcomctl32 -luxtheme -static
if %errorlevel% neq 0 goto :failed
nm "%TEMP%\ec_symcheck.exe" | findstr /i "mingw_pformat gdtoa" >nul
if %errorlevel% equ 0 (
    del "%TEMP%\ec_symcheck.exe" 2>nul
    echo   FAIL: MinGW printf engine is linked in.
    goto :failed
)
del "%TEMP%\ec_symcheck.exe" 2>nul
echo   OK: not linked.

echo.
echo [4/4] Self-test (placement, taskbar overlap, formats, locale, Run key)
echo ------------------------------------------------------------
REM FORTIFY + stack protector + UBSan (trap mode, no runtime): overruns and
REM undefined behaviour abort the test instead of passing silently.
g++ tests\selftest.cpp -o "%TEMP%\ec_selftest.exe" -mconsole ^
    -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers ^
    -O1 -D_FORTIFY_SOURCE=2 -fstack-protector-strong ^
    -fsanitize=undefined -fsanitize-undefined-trap-on-error -lssp ^
    -lgdi32 -luser32 -lgdiplus -lcomdlg32 -lole32 -luuid -ldwmapi -lcomctl32 -luxtheme -static
if %errorlevel% neq 0 goto :failed
"%TEMP%\ec_selftest.exe"
if %errorlevel% neq 0 goto :failed
del "%TEMP%\ec_selftest.exe" 2>nul

echo.
echo All checks passed.
if not defined NOPAUSE pause
endlocal
exit /b 0

:count
for /f %%A in ('findstr /c:%~1 EdgeClock.cpp ^| find /c /v ""') do set n1=%%A
for /f %%B in ('findstr /c:%~2 EdgeClock.cpp ^| find /c /v ""') do set n2=%%B
echo   %~1 = %n1%   vs   %~2 = %n2%
exit /b 0

:failed
echo.
echo CHECKS FAILED - see the output above.
if not defined NOPAUSE pause
endlocal
exit /b 1
