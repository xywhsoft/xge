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
if not exist "%SDK_DIR%\link.rsp" exit /b 1
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1
if /i not "%SDK_DIR%"=="%OUT_DIR%" copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
set "TEST=%OUT_DIR%\xui_terminal_win32_accessibility_test.exe"
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link gcc -std=c11 -O2 -Wall -Wextra -Werror -o "%TEST%" tests\xui\xui_terminal_win32_accessibility_test.c -luser32 -lole32 -loleaut32 -lm
if errorlevel 1 exit /b 1
"%TEST%"
if errorlevel 1 exit /b %errorlevel%
"%TEST%" --clipped-viewport 125
if errorlevel 1 exit /b %errorlevel%
"%TEST%" --clipped-viewport 150
if errorlevel 1 exit /b %errorlevel%
"%TEST%" --clipped-viewport 200
exit /b %errorlevel%
