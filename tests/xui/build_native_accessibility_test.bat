@echo off
setlocal
rem Optional arguments: SDK directory, output directory, probe argument.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
cd /d "%~dp0..\.." || exit /b 1
if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not defined OUT_DIR set "OUT_DIR=%SDK_DIR%\document"
if not exist "%SDK_DIR%\xge.dll" exit /b 1
if not exist "%SDK_DIR%\link.rsp" exit /b 1
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%" || exit /b 1
rem The executable's directory takes precedence over PATH; stage the selected DLL.
if /i not "%SDK_DIR%"=="%OUT_DIR%" (
    copy /Y "%SDK_DIR%\xge.dll" "%OUT_DIR%\xge.dll" >nul || exit /b 1
)
set "TEST=%OUT_DIR%\xui_native_accessibility_test.exe"
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link gcc -std=c11 -O2 -g -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -o "%TEST%" tests\xui\xui_native_accessibility_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -loleaut32 -luuid -lwinmm -lavrt
if errorlevel 1 exit /b %errorlevel%
set "PATH=%SDK_DIR%;%PATH%"
if not "%~3"=="" goto single_probe
"%TEST%"
if errorlevel 1 exit /b %errorlevel%
rem Start a fresh process for the global UI Automation focus subscription.
"%TEST%" --sliders
if errorlevel 1 exit /b %errorlevel%
"%TEST%" --range-values
if errorlevel 1 exit /b %errorlevel%
"%TEST%" --progress
if errorlevel 1 exit /b %errorlevel%
"%TEST%" --scrollbar-drag
exit /b %errorlevel%

:single_probe
"%TEST%" "%~3"
exit /b %errorlevel%
