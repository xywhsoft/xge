@echo off
setlocal
rem Arguments: SDK directory, output directory, optional --history-only, --publish-reentry-only, --rejected-undo-only or --mixed-delete-only.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
set "MODE="
if /i "%~3"=="--history-only" set "MODE=--history-only"
if /i "%~3"=="--publish-reentry-only" set "MODE=--publish-reentry-only"
if /i "%~3"=="--rejected-undo-only" set "MODE=--rejected-undo-only"
if /i "%~3"=="--mixed-delete-only" set "MODE=--mixed-delete-only"
if not "%~3"=="" if not defined MODE exit /b 2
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
set "EXE=%OUT_DIR%\xui_flow_graph_win32_events_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%EXE%" tests\xui\xui_flow_graph_win32_events_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -luser32 -lole32 -loleaut32 -luuid
if errorlevel 1 exit /b 1
"%EXE%" %MODE%
set "DIRECT_EXIT=%errorlevel%"
rem Continue after a completed assertion failure, not after a setup failure or timeout.
if not "%DIRECT_EXIT%"=="0" if not "%DIRECT_EXIT%"=="1" exit /b %DIRECT_EXIT%
"%EXE%" --popup %MODE%
set "POPUP_EXIT=%errorlevel%"
if not "%POPUP_EXIT%"=="0" exit /b %POPUP_EXIT%
exit /b %DIRECT_EXIT%
