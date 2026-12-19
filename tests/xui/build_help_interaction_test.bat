@echo off
setlocal
pushd "%~dp0..\.." || exit /b 1
call tools\build\ensure_xge_dll.bat
if errorlevel 1 (popd & exit /b 1)
python tests\xui\run_internal.py --sdk "build" --link gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -o build\xui_help_interaction_test.exe tests\xui\xui_help_interaction_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -lwinmm -lavrt
if errorlevel 1 (popd & exit /b 1)
build\xui_help_interaction_test.exe
set RESULT=%errorlevel%
popd
exit /b %RESULT%
