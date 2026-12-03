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
set "EXE=%OUT_DIR%\xui_dock_panel_win32_autohide_focus_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 -I"%HEADERS%" @config/includes.rsp -o "%EXE%" tests\xui\xui_dock_panel_win32_autohide_focus_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
if errorlevel 1 exit /b 1
"%EXE%"
if errorlevel 1 exit /b %errorlevel%
"%EXE%" --overlay-hit
if errorlevel 1 exit /b %errorlevel%
"%EXE%" --overlay-right-hit
if errorlevel 1 exit /b %errorlevel%
for %%E in (left right top bottom) do (
    "%EXE%" --dismissal-focus %%E
    if errorlevel 1 exit /b 1
    "%EXE%" --nested-overlay-hit %%E
    if errorlevel 1 exit /b 1
)
exit /b 0
