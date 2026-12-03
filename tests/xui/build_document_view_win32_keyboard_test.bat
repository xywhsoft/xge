@echo off
setlocal
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
set "FONT=%~f3"
pushd "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat
    if errorlevel 1 goto failed
    set "SDK_DIR=%CD%\build"
)
if not exist "%SDK_DIR%\xge.lib" goto no_sdk
if not exist "%SDK_DIR%\xge.dll" goto no_sdk
if not defined FONT set "FONT=%SystemRoot%\Fonts\arial.ttf"
if not exist "%FONT%" (
    echo [ERROR] Test font missing: "%FONT%"
    goto failed
)
if not defined CC set "CC=gcc"

if not defined OUT_DIR set "OUT_DIR=%SDK_DIR%"
if not exist "%OUT_DIR%\" mkdir "%OUT_DIR%" || goto failed
if /I not "%OUT_DIR%"=="%SDK_DIR%" (
    copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || goto failed
)
set "TEST=%OUT_DIR%\xui_document_view_win32_keyboard_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_document_view_win32_keyboard_test.c "%SDK_DIR%\xge.lib" -lm -luser32
if errorlevel 1 goto failed
"%TEST%" "%FONT%"
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%

:no_sdk
echo [ERROR] xge.lib and xge.dll are required in "%SDK_DIR%"
:failed
popd
exit /b 1
