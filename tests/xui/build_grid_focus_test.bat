@echo off
setlocal
where gcc >nul 2>nul
if errorlevel 1 exit /b 1
call tools\build\ensure_xge_dll.bat
if errorlevel 1 exit /b %errorlevel%
python tests\xui\run_internal.py --sdk "build" --link gcc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -o build\xui_grid_focus_test.exe tests\xui\xui_grid_focus_test.c -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt
if errorlevel 1 exit /b %errorlevel%
build\xui_grid_focus_test.exe
exit /b %errorlevel%
