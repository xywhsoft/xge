@echo off
setlocal
rem Optional arguments: SDK directory, output directory, and --selection-scale, --membership, --item-state, or --identity-scale.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
set "MODE=%~3"
if defined MODE if /i not "%MODE%"=="--selection-scale" if /i not "%MODE%"=="--membership" if /i not "%MODE%"=="--item-state" if /i not "%MODE%"=="--identity-scale" exit /b 2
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
if not defined CC set "CC=gcc"
set "TEST=%OUT_DIR%\xui_tree_view_win32_events_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 "-I%SDK_DIR%\source\include" @config/includes.rsp -o "%TEST%" tests\xui\xui_tree_view_win32_events_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -luser32 -lole32 -loleaut32 -luuid
if errorlevel 1 exit /b 1
"%TEST%" %MODE%
exit /b %errorlevel%
