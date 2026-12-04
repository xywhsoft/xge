@echo off
setlocal
rem Pass an existing Windows SDK directory and a scratch output directory.
if "%~2"=="" exit /b 2
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 1
if not defined CC set "CC=gcc"
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\xge.lib" exit /b 1
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1
if /i not "%SDK_DIR%"=="%OUT_DIR%" copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
set "TEST=%OUT_DIR%\xui_workflow_summary_pixel_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp ^
    -o "%TEST%" tests\xui\xui_workflow_summary_pixel_test.c "%SDK_DIR%\xge.lib"
if errorlevel 1 exit /b 1
"%TEST%"
exit /b %errorlevel%
