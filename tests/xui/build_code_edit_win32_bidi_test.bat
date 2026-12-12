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
set "TEST=%OUT_DIR%\xui_code_edit_win32_bidi_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_code_edit_win32_bidi_test.c "%SDK_DIR%\xge.lib" -luser32 -lole32 -loleaut32 -luuid -lm
if errorlevel 1 exit /b 1
"%TEST%"
if errorlevel 1 exit /b 1
"%TEST%" --tab
if errorlevel 1 exit /b 1
"%TEST%" --wrap
if errorlevel 1 exit /b 1
"%TEST%" --uia-wrap
if errorlevel 1 exit /b 1
"%TEST%" --wrap-bounds
if errorlevel 1 exit /b 1
"%TEST%" --virtual
if errorlevel 1 exit /b 1
"%TEST%" --virtual-long
if errorlevel 1 exit /b 1
"%TEST%" --virtual-tabs
if errorlevel 1 exit /b 1
"%TEST%" --virtual-reflow
if errorlevel 1 exit /b 1
"%TEST%" --reflow-long
if errorlevel 1 exit /b 1
"%TEST%" --reflow-kerning
exit /b %errorlevel%
