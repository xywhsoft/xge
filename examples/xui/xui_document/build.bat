@echo off
setlocal
set "runtime=%~f1"
cd /d "%~dp0\..\..\.." || exit /b 1
if not exist artifacts\xui-document-rebuild mkdir artifacts\xui-document-rebuild || exit /b 1
if not defined runtime (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "runtime=%CD%\build"
)
if not exist "%runtime%\xge.dll" exit /b 1
if not exist "%runtime%\xge.lib" exit /b 1
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL @config/includes.rsp -o "%runtime%\xui_document.exe" examples\xui\xui_document\main.c "%runtime%\xge.lib" -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -lwinmm -lavrt
exit /b %errorlevel%
