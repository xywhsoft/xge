@echo off
setlocal
set "SDK_DIR=%~f1"
pushd "%~dp0..\.." || exit /b 1

if not defined SDK_DIR (
    set "SDK_DIR=%CD%\build\timeline-values-debug"
    goto diagnostic_build
)
goto test_build

:diagnostic_build
python tools\build\build.py default "%SDK_DIR%" --define XRT_MODULE_MEMORY_DEBUG=1 --define XGE_ENABLE_HARFBUZZ=0
if errorlevel 1 goto failed

:test_build
if not exist "%SDK_DIR%\xge.lib" goto no_sdk
if not exist "%SDK_DIR%\xge.dll" goto no_sdk
set "TEST=%SDK_DIR%\xui_timeline_values_test.exe"
if not defined CC set "CC=gcc"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%TEST%" tests\xui\xui_timeline_values_test.c tests\xui\xui_test_proxy.c "%SDK_DIR%\xge.lib" -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt
if errorlevel 1 goto failed
"%TEST%"
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%

:no_sdk
echo [ERROR] xge.lib and xge.dll with XRT_MODULE_MEMORY_DEBUG are required in "%SDK_DIR%"
:failed
popd
exit /b 1
