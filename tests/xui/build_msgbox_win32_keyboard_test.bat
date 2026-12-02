@echo off
setlocal
rem Optional arguments: SDK directory, executable output directory.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 1
if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not defined OUT_DIR set "OUT_DIR=%SDK_DIR%"
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\xge.lib" exit /b 1
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1
if /i not "%SDK_DIR%"=="%OUT_DIR%" copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
for %%T in (xui_msgbox_win32_keyboard_test xui_msgbox_win32_accessibility_test) do (
    gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%OUT_DIR%\%%T.exe" "tests\xui\%%T.c" tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -luser32 -lole32 -loleaut32 -luuid -lm || exit /b 1
    "%OUT_DIR%\%%T.exe" || exit /b 1
)
exit /b 0
