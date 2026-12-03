@echo off
setlocal
rem Optional arguments: candidate SDK, output directory, pinned header directory, baseline SDK.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
set "HEADERS=%~f3"
set "BASELINE=%~f4"
cd /d "%~dp0..\.." || exit /b 1
if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not defined OUT_DIR set "OUT_DIR=%SDK_DIR%"
if not defined HEADERS set "HEADERS=%CD%\include"
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\xge.lib" exit /b 1
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1
if /i not "%SDK_DIR%"=="%OUT_DIR%" copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
if not defined CC set "CC=gcc"
set "NAME=xui_document_view_win32_link_setfocus_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 -I"%HEADERS%" @config/includes.rsp -o "%OUT_DIR%\%NAME%" tests\xui\xui_document_view_win32_link_setfocus_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -luser32 -lole32 -loleaut32 -luuid
if errorlevel 1 exit /b 1
if defined BASELINE (
    if not exist "%OUT_DIR%\baseline" mkdir "%OUT_DIR%\baseline" || exit /b 1
    copy /Y "%BASELINE%\xge.dll" "%OUT_DIR%\baseline\xge.dll" >nul || exit /b 1
    copy /Y "%OUT_DIR%\%NAME%" "%OUT_DIR%\baseline\%NAME%" >nul || exit /b 1
    echo Pinned baseline ^(behavioral failures expected^):
    "%OUT_DIR%\baseline\%NAME%"
    if errorlevel 2 exit /b 2
    if not errorlevel 1 exit /b 1
)
echo Candidate:
"%OUT_DIR%\%NAME%"
exit /b %errorlevel%
