@echo off
setlocal
set "runtime=%~f1"
cd /d "%~dp0\..\.." || exit /b 1
if not defined runtime (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "runtime=%CD%\build"
)
if not exist "%runtime%\xge.dll" exit /b 1
if not exist "%runtime%\link.rsp" exit /b 1
set "out=%runtime%\xui_color_picker_win32_accessibility_test.exe"
python tests\xui\run_internal.py --sdk "%runtime%" --link gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -o "%out%" tests/xui/xui_color_picker_win32_accessibility_test.c -lm -luser32 -lole32 -loleaut32
if errorlevel 1 exit /b 1
"%out%"
if errorlevel 1 exit /b %errorlevel%
"%out%" --value-events
if errorlevel 1 exit /b %errorlevel%
"%out%" --owner-values
exit /b %errorlevel%
