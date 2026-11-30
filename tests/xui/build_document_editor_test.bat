@echo off
setlocal
rem Optional: pass an isolated directory containing a prebuilt xge.dll and xge.lib.
set "runtime=%~f1"
cd /d "%~dp0\..\.." || exit /b 1
if not defined runtime (
    call tools\build\ensure_xge_dll.bat
    if errorlevel 1 exit /b 1
    set "runtime=%CD%\build"
    set "output=%CD%\build\document"
    set "run_dir=%CD%"
) else (
    set "output=%runtime%"
    set "run_dir=%runtime%"
)
if not exist "%runtime%\xge.dll" exit /b 1
if not exist "%runtime%\xge.lib" exit /b 1
if not exist "%output%" mkdir "%output%" || exit /b 1
if not exist "%run_dir%\build\document" mkdir "%run_dir%\build\document" || exit /b 1
gcc -std=c11 -O2 -g -Wall -Wextra -Werror -Wno-unused-function @config/includes.rsp -DXGE_DLL -DXUI_DLL -o "%output%\xui_document_editor_test.exe" tests\xui\xui_document_editor_test.c tests\xui\xui_test_proxy.c src\xui\core\xui_unicode.c "%runtime%\xge.lib" -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -lwinmm -lavrt
if errorlevel 1 exit /b 1
set "PATH=%runtime%;%PATH%"
pushd "%run_dir%" || exit /b 1
"%output%\xui_document_editor_test.exe"
set "result=%errorlevel%"
popd
exit /b %result%
