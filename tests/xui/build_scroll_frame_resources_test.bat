@echo off
setlocal
rem Usage: build_scroll_frame_resources_test.bat [SDK_DIR] [OUT_DIR]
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

set "TEST=%OUT_DIR%\xui_scroll_frame_resources_test.exe"
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -o "%TEST%" tests\xui\xui_scroll_frame_resources_test.c -lm -luser32 -lole32
if errorlevel 1 exit /b 1
rem The current directory also participates in Windows DLL search.
cd /d "%OUT_DIR%" || exit /b 1
set "PATH=%SDK_DIR%;%PATH%"
"%TEST%"
exit /b %errorlevel%
