@echo off
setlocal
set "SDK_DIR=%~f1"
cd /d "%~dp0..\.." || exit /b 1

where gcc >nul 2>nul
if errorlevel 1 (
    echo [ERROR] gcc not found in PATH
    exit /b 1
)
if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat
    if errorlevel 1 exit /b 1
    set "SDK_DIR=build"
)
if not exist "%SDK_DIR%\link.rsp" goto no_sdk
if not exist "%SDK_DIR%\xge.dll" goto no_sdk

set "OUT=%SDK_DIR%\xui_cascader_interaction_test.exe"
echo [XUI] Building xui_cascader_interaction_test...
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link gcc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -o "%OUT%" tests\xui\xui_cascader_interaction_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt
if errorlevel 1 exit /b 1
"%OUT%"
exit /b %errorlevel%

:no_sdk
echo [ERROR] link.rsp and xge.dll are required in "%SDK_DIR%"
exit /b 1
