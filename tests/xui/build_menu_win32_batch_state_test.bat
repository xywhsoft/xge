@echo off
setlocal
if "%~2"=="" (
    echo Usage: %~nx0 SDK_DIR NEW_OUTPUT_DIR [--nested-batch ^| --replace-in-close]
    exit /b 2
)
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 2
if not exist "%SDK_DIR%\xge.dll" exit /b 2
if not exist "%SDK_DIR%\xge.lib" exit /b 2
if exist "%OUT_DIR%" (
    echo Output directory already exists: "%OUT_DIR%"
    exit /b 2
)
mkdir "%OUT_DIR%" || exit /b 2
copy /y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 2
set "TEST=%OUT_DIR%\xui_menu_win32_batch_state_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests/xui/xui_menu_win32_batch_state_test.c tests/xui/xui_test_proxy.c "%SDK_DIR%\xge.lib" -lgdi32 -luser32 -lole32 -loleaut32 -lm
if errorlevel 1 exit /b 2
"%TEST%" %3
exit /b %errorlevel%
