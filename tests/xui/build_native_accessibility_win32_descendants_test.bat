@echo off
setlocal
rem Optional arguments: SDK directory, output directory, probe mode, size.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 1
if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not defined OUT_DIR set "OUT_DIR=%SDK_DIR%\document"
if not exist "%SDK_DIR%\xge.lib" exit /b 1
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1
if /i not "%SDK_DIR%"=="%OUT_DIR%" copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
set "TEST=%OUT_DIR%\xui_native_accessibility_win32_descendants_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -DXGE_DLL -DXUI_DLL @config/includes.rsp -o "%TEST%" tests\xui\xui_native_accessibility_win32_descendants_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lole32 -loleaut32 -luuid -lgdi32 -luser32
if errorlevel 1 exit /b 1
if not "%~4"=="" goto sized
if not "%~3"=="" goto single
"%TEST%"
if errorlevel 1 exit /b 1
"%TEST%" --document 4
if errorlevel 1 exit /b 1
"%TEST%" --source-mode
if errorlevel 1 exit /b 1
"%TEST%" --metadata
if errorlevel 1 exit /b 1
"%TEST%" --cache-budget
exit /b %errorlevel%

:single
"%TEST%" "%~3"
exit /b %errorlevel%

:sized
"%TEST%" "%~3" "%~4"
exit /b %errorlevel%
