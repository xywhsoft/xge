@echo off
setlocal DisableDelayedExpansion
pushd "%~dp0..\.." || exit /b 1
set "FAMILY=%~1"
if not defined FAMILY set "FAMILY=choices"
set "SOURCE=tests\xui\xui_style_basic_%FAMILY%_test.c"
set "OUT=build\xui_style_basic_%FAMILY%_test.exe"
if not exist "%SOURCE%" (popd & exit /b 1)
call tools\build\ensure_xge_dll.bat
if errorlevel 1 (popd & exit /b 1)
gcc -O2 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%OUT%" "%SOURCE%" tests\xui\xui_test_proxy.c build\xge.lib -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lwinmm -lavrt
if errorlevel 1 (popd & exit /b 1)
"%OUT%"
set "RESULT=%errorlevel%"
popd
exit /b %RESULT%
