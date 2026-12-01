@echo off
setlocal
set "SDK_DIR=%~f1"
cd /d "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=build"
)
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\xge.lib" exit /b 1

set "TEST=%SDK_DIR%\xui_carousel_win32_accessibility_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_carousel_win32_accessibility_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -luser32 -lole32 -loleaut32 -luuid
if errorlevel 1 exit /b 1
"%TEST%"
if errorlevel 1 exit /b %errorlevel%
"%TEST%" --content
exit /b %errorlevel%
