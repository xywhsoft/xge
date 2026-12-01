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
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%runtime%\xui_native_editor_font_test.exe" tests\xui\xui_native_editor_font_test.c "%runtime%\xge.lib" -lm -luser32 -lole32
if errorlevel 1 exit /b 1
"%runtime%\xui_native_editor_font_test.exe"
exit /b %errorlevel%
