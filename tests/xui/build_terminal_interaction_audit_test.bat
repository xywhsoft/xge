@echo off
setlocal
set "SDK_DIR=%~f1"
pushd "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat
    if errorlevel 1 goto failed
    set "SDK_DIR=%CD%\build"
)
if not exist "%SDK_DIR%\link.rsp" goto no_sdk
if not exist "%SDK_DIR%\xge.dll" goto no_sdk
if not defined CC set "CC=gcc"

set "TEST=%SDK_DIR%\xui_terminal_interaction_audit_test.exe"
python tests\xui\run_internal.py --sdk "%SDK_DIR%" --link "%CC%" -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -o "%TEST%" tests\xui\xui_terminal_interaction_audit_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt
if errorlevel 1 goto failed
"%TEST%"
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%

:no_sdk
echo [ERROR] link.rsp and xge.dll are required in "%SDK_DIR%"
:failed
popd
exit /b 1
