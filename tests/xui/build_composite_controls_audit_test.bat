@echo off
setlocal
set "SDK_DIR=%~f1"
cd /d "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=build"
)
if not exist "%SDK_DIR%\xge.lib" exit /b 1
if not exist "%SDK_DIR%\xge.dll" exit /b 1

for %%T in (xui_accordion_win32_keyboard_test xui_panel_round37_test xui_tag_input_test) do (
    gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%SDK_DIR%\%%T.exe" tests\xui\%%T.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -luser32 -lole32
    if errorlevel 1 exit /b 1
    if "%%T"=="xui_tag_input_test" (
        "%SDK_DIR%\%%T.exe" audit
    ) else (
        "%SDK_DIR%\%%T.exe"
    )
    if errorlevel 1 exit /b 1
)
exit /b 0
