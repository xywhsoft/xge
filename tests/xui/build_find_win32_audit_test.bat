@echo off
setlocal
rem Arguments: SDK directory, output directory, optional --offscreen for focus events.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
set "MODE=%~3"
cd /d "%~dp0..\.." || exit /b 1
if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not defined OUT_DIR set "OUT_DIR=%SDK_DIR%"
if not defined MODE set "MODE=--query-only"
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\link.rsp" exit /b 1
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1
if /i not "%SDK_DIR%"=="%OUT_DIR%" copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
if not defined CC set "CC=gcc"
set "FLAGS=-std=c11 -O2 -Wall -Wextra -Werror
set "MATCHES=%OUT_DIR%\xui_find_matches_test.exe"
set "UIA=%OUT_DIR%\xui_find_win32_uia_reopen_test.exe"
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link "%CC%" %FLAGS% -o "%MATCHES%" tests\xui\xui_find_matches_test.c -lm
if errorlevel 1 exit /b 1
"%MATCHES%"
if errorlevel 1 exit /b %errorlevel%
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link "%CC%" %FLAGS% -o "%UIA%" tests\xui\xui_find_win32_uia_reopen_test.c -lm -luser32 -lole32 -loleaut32 -luuid
if errorlevel 1 exit /b 1
"%UIA%" "%MODE%"
exit /b %errorlevel%
