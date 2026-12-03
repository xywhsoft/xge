@echo off
setlocal
rem Usage: build_tree_view_win32_batch_state_test.bat SDK_DIR OUT_DIR [--scale]
rem SDK_DIR contains xge.dll, xge.lib and the matching source\include.
if "%~1"=="" exit /b 2
if "%~2"=="" exit /b 2
if not "%~4"=="" exit /b 2
if not "%~3"=="" if not "%~3"=="--scale" exit /b 2
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
set "MODE=%~3"
if /i "%SDK_DIR%"=="%OUT_DIR%" exit /b 2
if not exist "%SDK_DIR%\xge.dll" exit /b 2
if not exist "%SDK_DIR%\xge.lib" exit /b 2
if not exist "%SDK_DIR%\source\include\xui.h" exit /b 2
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 2
set "TMP=%OUT_DIR%"
set "TEMP=%OUT_DIR%"
cd /d "%~dp0..\.." || exit /b 2
if not defined CC set "CC=gcc"
set "TEST=%OUT_DIR%\xui_tree_view_win32_batch_state_test.exe"
copy /y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 2
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 "-I%SDK_DIR%\source\include" "-I%SDK_DIR%\source\src\xui\accessibility" @config/includes.rsp -o "%TEST%" tests\xui\xui_tree_view_win32_batch_state_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -luser32 -lole32 -loleaut32 -luuid
if errorlevel 1 exit /b 2
"%TEST%" %MODE%
exit /b %errorlevel%
