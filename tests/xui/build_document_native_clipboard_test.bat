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
) else (
    set "output=%runtime%"
)
if not exist "%runtime%\xge.dll" exit /b 1
if not exist "%runtime%\link.rsp" exit /b 1
if not exist "%output%" mkdir "%output%" || exit /b 1
python tests\xui\run_internal.py --sdk "%runtime%" --link gcc -std=c11 -O2 -g -Wall -Wextra -Werror -o "%output%\xui_document_native_clipboard_test.exe" tests\xui\xui_document_native_clipboard_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -lwinmm -lavrt
if errorlevel 1 exit /b 1
set "PATH=%runtime%;%PATH%"
"%output%\xui_document_native_clipboard_test.exe"
exit /b %errorlevel%
