@echo off
setlocal
set "SDK_DIR=%~f1"
pushd "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat
    if errorlevel 1 goto failed
    set "SDK_DIR=%CD%\build"
)
if not exist "%SDK_DIR%\xge.lib" goto no_sdk
if not exist "%SDK_DIR%\xge.dll" goto no_sdk
if not defined CC set "CC=gcc"

set "TEST=%SDK_DIR%\xui_dock_panel_win32_float_resize_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_dock_panel_win32_float_resize_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lgdi32 -luser32 -lm
if errorlevel 1 goto failed
"%TEST%"
if errorlevel 1 goto failed

popd
exit /b 0

:no_sdk
echo [ERROR] xge.lib and xge.dll are required in "%SDK_DIR%"
:failed
popd
exit /b 1
