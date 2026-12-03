@echo off
setlocal
rem Optional arguments: SDK directory and executable output directory.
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
if not exist "%OUT_DIR%\" mkdir "%OUT_DIR%" || exit /b 1
if /i not "%SDK_DIR%"=="%OUT_DIR%" copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
if not defined CC set "CC=gcc"
set "HEADERS=%CD%\include"
if exist "%SDK_DIR%\source\include\xui.h" set "HEADERS=%SDK_DIR%\source\include"
set "EXE=%OUT_DIR%\xui_find_consumer_budget_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 -I"%HEADERS%" @config/includes.rsp -o "%EXE%" tests\xui\xui_find_consumer_budget_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm
if errorlevel 1 exit /b %errorlevel%
"%EXE%"
exit /b %errorlevel%
