@echo off
setlocal
rem Usage: build_file_dialog_win32_accessibility_test.bat [SDK_DIR] [OUT_DIR] [/build-only]
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\xge.lib" exit /b 1
if not defined OUT_DIR set "OUT_DIR=%SDK_DIR%"
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1

set "TEST=%OUT_DIR%\xui_file_dialog_win32_accessibility_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_file_dialog_win32_accessibility_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -Wl,--no-insert-timestamp -lm -luser32 -lole32 -loleaut32 -luuid -limm32
if errorlevel 1 exit /b 1
if /I "%~3"=="/build-only" exit /b 0
if /I not "%OUT_DIR%"=="%SDK_DIR%" if exist "%OUT_DIR%\xge.dll" (
    echo [XUI] Output directory contains an xge.dll that would override the requested SDK.
    exit /b 1
)
set "PATH=%SDK_DIR%;%PATH%"
cd /d "%OUT_DIR%" || exit /b 1
"%TEST%"
exit /b %errorlevel%
