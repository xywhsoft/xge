@echo off
setlocal
if "%~2"=="" (
    echo Usage: %~nx0 SDK_DIR OUT_DIR
    exit /b 2
)
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 2
if /i "%SDK_DIR%"=="%OUT_DIR%" exit /b 2
if not exist "%SDK_DIR%\xge.dll" exit /b 2
if not exist "%SDK_DIR%\xge.lib" exit /b 2
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 2
copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 2
set "TEST=%OUT_DIR%\xui_code_edit_win32_ime_range_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_code_edit_win32_ime_range_test.c "%SDK_DIR%\xge.lib" -luser32 -lm
if errorlevel 1 exit /b 2
"%TEST%" "res\xui\document_web\fonts\KaTeX_Typewriter-Regular.ttf"
exit /b %errorlevel%
