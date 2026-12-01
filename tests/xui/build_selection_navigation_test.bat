@echo off
setlocal
set "SDK_DIR=%~f1"
cd /d "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=build"
)
if not exist "%SDK_DIR%\xge.dll" goto no_sdk
if not exist "%SDK_DIR%\xge.lib" goto no_sdk

for %%T in (
    xui_icon_picker_audit_test
    xui_cascader_round35_keyboard_visibility_test
    xui_inventory_grid_round35_keyboard_reveal_test
    xui_timeline_round35_playhead_clamp_test
) do (
    gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%SDK_DIR%\%%T.exe" tests\xui\%%T.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -luser32 -lole32
    if errorlevel 1 exit /b 1
    "%SDK_DIR%\%%T.exe"
    if errorlevel 1 exit /b 1
)
exit /b 0

:no_sdk
echo [ERROR] xge.lib and xge.dll are required in "%SDK_DIR%"
exit /b 1
