@echo off
setlocal
rem Arguments: SDK directory and scratch executable output directory.
if "%~2"=="" exit /b 2
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
if /i "%SDK_DIR%"=="%OUT_DIR%" exit /b 2
cd /d "%~dp0..\.." || exit /b 1
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\xge.lib" exit /b 1
if not exist "%OUT_DIR%\tmp" mkdir "%OUT_DIR%\tmp" || exit /b 1
set "TMP=%OUT_DIR%\tmp"
set "TEMP=%TMP%"
set "TMPDIR=%TMP%"
copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
set "TEST=%OUT_DIR%\xui_combobox_win32_popup_scroll_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_combobox_win32_popup_scroll_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lgdi32 -luser32 -lm
if errorlevel 1 exit /b 1
cd /d "%OUT_DIR%" || exit /b 1
"%TEST%"
exit /b %errorlevel%
