@echo off
setlocal
rem Optional arguments: SDK directory, output directory.
set "SDK=%~f1"
set "OUT=%~f2"
cd /d "%~dp0..\.." || exit /b 1
if not defined SDK (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK=%CD%\build"
)
if not defined OUT set "OUT=%CD%\build\window-win32"
if not exist "%SDK%\xge.dll" exit /b 1
if not exist "%SDK%\xge.lib" exit /b 1
if /i "%SDK%"=="%OUT%" exit /b 1
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
copy /Y "%SDK%\xge.dll" "%OUT%\xge.dll" >nul || exit /b 1
gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%OUT%\xui_window_win32_test.exe" tests\xui\xui_window_win32_test.c tests\xui\xui_test_proxy.c "%SDK%\xge.lib" -lm -luser32 -lole32
if errorlevel 1 exit /b 1
"%OUT%\xui_window_win32_test.exe"
exit /b %errorlevel%
