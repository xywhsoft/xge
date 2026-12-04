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
set "TEST=%OUT_DIR%\xui_input_widget_win32_accessibility_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -Itests/xui -o "%TEST%" tests\xui\xui_input_widget_win32_accessibility_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -luser32 -lole32 -loleaut32 -luuid -limm32
if errorlevel 1 exit /b 1
"%TEST%" --require-password-events --require-text-pattern
if errorlevel 1 exit /b 1
"%TEST%" --code-edit
if errorlevel 1 exit /b 1
"%TEST%" --code-edit-wrap
if errorlevel 1 exit /b 1
"%TEST%" --code-edit-bounded
if errorlevel 1 exit /b 1
"%TEST%" --code-edit-bounded-remote
exit /b %errorlevel%
