@echo off
setlocal
pushd "%~dp0..\.." || exit /b 1
if not exist build mkdir build
call tools\build\ensure_xge_dll.bat
if errorlevel 1 (popd & exit /b 1)
set TEST_SRC=tests\xui\xui_style_containers_test.c
set TEST_OUT=build\xui_style_containers_test.exe
if "%~1"=="--regression" (
    set TEST_SRC=tests\xui\xui_%~2_test.c
    set TEST_OUT=build\xui_style_containers_%~2_test.exe
    goto build
)
:build
python tests\xui\run_internal.py --sdk "build" --link gcc -O0 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -o %TEST_OUT% %TEST_SRC% -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt -luuid
if errorlevel 1 (popd & exit /b 1)
%TEST_OUT% %*
set RESULT=%errorlevel%
popd
exit /b %RESULT%
