@echo off
setlocal
pushd "%~dp0..\.." || exit /b 1
if not exist build mkdir build
call tools\build\ensure_xge_dll.bat
if errorlevel 1 (popd & exit /b 1)
python tests\xui\run_internal.py --sdk "build" --link gcc -O0 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -o build\xui_prepare_paint_test.exe tests\xui\xui_prepare_paint_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -luuid -lwinmm -lavrt
if errorlevel 1 (popd & exit /b 1)
build\xui_prepare_paint_test.exe %*
set RESULT=%errorlevel%
popd
exit /b %RESULT%
