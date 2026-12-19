@echo off
setlocal
set "SDK_DIR=%~f1"
cd /d "%~dp0..\.." || exit /b 1

if not defined SDK_DIR set "SDK_DIR=build\list-view-debug"
if not exist "%SDK_DIR%\link.rsp" (
    python tools\build\build.py default "%SDK_DIR%" --define XRT_MODULE_MEMORY_DEBUG=1 --define XGE_ENABLE_HARFBUZZ=0
    if errorlevel 1 exit /b 1
)
if not exist "%SDK_DIR%\link.rsp" goto no_sdk
if not exist "%SDK_DIR%\xge.dll" goto no_sdk

set "TEST=%SDK_DIR%\xui_list_virtual_owned_test.exe"
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -o "%TEST%" tests\xui\xui_list_virtual_owned_test.c -lm -luser32 -lole32
if errorlevel 1 exit /b 1
"%TEST%"
exit /b %errorlevel%

:no_sdk
echo [ERROR] link.rsp and xge.dll with XRT_MODULE_MEMORY_DEBUG are required in "%SDK_DIR%"
exit /b 1
