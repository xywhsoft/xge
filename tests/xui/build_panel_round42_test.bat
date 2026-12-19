@echo off
setlocal
rem Usage: build_panel_round42_test.bat [SDK_DIR] [OUT_DIR]
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\link.rsp" exit /b 1
if not defined OUT_DIR set "OUT_DIR=%SDK_DIR%"
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1
if /I not "%OUT_DIR%"=="%SDK_DIR%" if exist "%OUT_DIR%\xge.dll" (
    echo [XUI] Output directory contains an xge.dll that would override the requested SDK.
    exit /b 1
)

set "FLAGS=-std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function
set "LIBS=-lm -luser32 -lole32 -loleaut32 -luuid -limm32"
set "PATH=%SDK_DIR%;%PATH%"
for %%T in (xui_panel_round42_test xui_panel_win32_accessibility_test) do (
    python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link gcc %FLAGS% -o "%OUT_DIR%\%%T.exe" "tests\xui\%%T.c" %LIBS%
    if errorlevel 1 exit /b 1
    "%OUT_DIR%\%%T.exe"
    if errorlevel 1 exit /b 1
)
exit /b 0
