@echo off
setlocal
cd /d "%~dp0..\.."
call tools\build\ensure_xge_dll.bat
if errorlevel 1 exit /b %errorlevel%
if not exist build\document mkdir build\document
gcc -std=c11 -O2 -g -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter @config/includes.rsp -DXGE_DLL -DXUI_DLL -o build\document\xui_native_accessibility_test.exe tests\xui\xui_native_accessibility_test.c tests\xui\xui_test_proxy.c src\xui\core\xui_unicode.c build\xge.lib -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -loleaut32 -luuid -lwinmm -lavrt
if errorlevel 1 exit /b %errorlevel%
set PATH=%CD%\build;%PATH%
build\document\xui_native_accessibility_test.exe
if errorlevel 1 exit /b %errorlevel%
rem Start a fresh process for the global UI Automation focus subscription.
build\document\xui_native_accessibility_test.exe --sliders
if errorlevel 1 exit /b %errorlevel%
build\document\xui_native_accessibility_test.exe --range-values
if errorlevel 1 exit /b %errorlevel%
build\document\xui_native_accessibility_test.exe --progress
exit /b %errorlevel%
