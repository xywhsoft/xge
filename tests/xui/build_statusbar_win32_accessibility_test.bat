@echo off
setlocal
set "SDK_DIR=%~f1"
cd /d "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=build"
)
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\link.rsp" exit /b 1

set "TEST=%SDK_DIR%\xui_statusbar_win32_accessibility_test.exe"
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link gcc -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -Isrc/xui/accessibility -o "%TEST%" tests\xui\xui_statusbar_win32_accessibility_test.c -lm -luser32 -lole32 -loleaut32 -luuid
if errorlevel 1 exit /b 1
"%TEST%"
exit /b %errorlevel%
