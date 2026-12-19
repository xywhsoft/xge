@echo off
setlocal
pushd "%~dp0..\.." || exit /b 1

call tools\build\ensure_xge_dll.bat
if errorlevel 1 (popd & exit /b 1)

rem Inspect private history storage without adding a public testing API.
set OUT=build\xui_terminal_history_memory_test.exe
set FLAGS=-O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %OUT% tests\xui\xui_terminal_history_memory_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
if errorlevel 1 (popd & exit /b 1)
%OUT% %*
set RESULT=%errorlevel%
popd
exit /b %RESULT%
