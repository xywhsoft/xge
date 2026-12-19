@echo off
setlocal
rem Usage: build_toast_bounds_test.bat [SDK_DIR] [OUT_DIR] [run-only]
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

set "TEST=%OUT_DIR%\xui_toast_bounds_test.exe"
if /I not "%~3"=="run-only" (
    python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link gcc -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -o "%TEST%" tests\xui\xui_toast_bounds_test.c -lm
    if errorlevel 1 exit /b 1
)
set "PATH=%SDK_DIR%;%PATH%"
"%TEST%"
exit /b %errorlevel%
