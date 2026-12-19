@echo off
setlocal
pushd "%~dp0..\.." || exit /b 1
if not exist build mkdir build
call tools\build\ensure_xge_dll.bat
if errorlevel 1 (popd & exit /b 1)
set TEST_SRC=tests\xui\xui_style_containers_adapter_test.c
set TEST_OUT=build\xui_style_containers_adapter_test.exe
if "%~1"=="collection" (
    set TEST_SRC=tests\xui\xui_style_collections_table_test.c
    set TEST_OUT=build\xui_style_containers_collection_table_test.exe
)
set TEST_INCLUDE=
if not "%~2"=="" set TEST_INCLUDE=-I"%~2"
python tests\xui\run_internal.py --sdk "build" --link gcc -O0 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type %TEST_INCLUDE% -o %TEST_OUT% %TEST_SRC% -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -luuid -lwinmm -lavrt
if errorlevel 1 (popd & exit /b 1)
%TEST_OUT%
set RESULT=%errorlevel%
popd
exit /b %RESULT%
