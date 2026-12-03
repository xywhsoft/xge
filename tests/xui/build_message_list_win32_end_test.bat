@echo off
setlocal
rem Optional arguments: SDK directory, executable output directory, test font.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
set "FONT=%~f3"
cd /d "%~dp0..\.." || exit /b 1
if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not defined OUT_DIR set "OUT_DIR=%SDK_DIR%"
if not defined FONT set "FONT=%SystemRoot%\Fonts\arial.ttf"
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\xge.lib" exit /b 1
if not exist "%FONT%" exit /b 1
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1
if /i not "%SDK_DIR%"=="%OUT_DIR%" copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
set "TEST=%OUT_DIR%\xui_message_list_win32_end_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_message_list_win32_end_test.c "%SDK_DIR%\xge.lib" -luser32 -lm
if errorlevel 1 exit /b 1
"%TEST%" "%FONT%"
exit /b %errorlevel%
