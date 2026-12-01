@echo off
setlocal
set "runtime=%~f1"
cd /d "%~dp0\..\.." || exit /b 1
if not defined runtime (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "runtime=%CD%\build"
)
if not exist "%runtime%\xge.dll" exit /b 1
if not exist "%runtime%\xge.lib" exit /b 1
gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%runtime%\xui_default_font_controls_test.exe" tests\xui\xui_default_font_controls_test.c tests\xui\xui_test_proxy.c "%runtime%\xge.lib" -lm -luser32 -lole32
if errorlevel 1 exit /b %errorlevel%
"%runtime%\xui_default_font_controls_test.exe"
exit /b %errorlevel%
